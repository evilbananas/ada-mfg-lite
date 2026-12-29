// ReShade addon: finds NVIDIA's frame generation DLLs as the game loads them,
// patches them (unlock.cpp), and can override the multiplier the game asks for.
#include <windows.h>

#include <d3d12.h>
#include <winternl.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cwctype>
#include <memory>
#include <string>
#include <vector>

#define ImTextureID ImU64
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <MinHook.h>
#include <sl.h>
#include <sl_dlss_g.h>

#include "hud.hpp"
#include "unlock.hpp"

extern "C" __declspec(dllexport) const char* NAME = "Ada MFG Lite";
extern "C" __declspec(dllexport) const char* DESCRIPTION =
    "Unlocks 3x to 6x DLSS Multi Frame Generation on GeForce RTX 40 cards.";

namespace {

constexpr const char* kSection = "ADA_MFG_LITE";
constexpr const char* kTabTitle = "MFG Lite";
constexpr unsigned kMaxMultiplier = 6;

struct Settings {
  std::atomic<unsigned> multiplier{0};  // 0 leaves the game's choice alone
  std::atomic<bool> software_pacing{false};
  std::atomic<int> timing_method{0};  // timing::Method
  std::atomic<hud::Mode> hud_mode{hud::Mode::kAuto};
} g_settings;

// Everything the panel shows about one DLL.
struct LoadedProvider {
  uint8_t* base;
  std::wstring path;
  pe::Version version;
  bool early;  // patched while loading, before anything could read its limits
  unlock::Provider result;
};

struct LoadedPlugin {
  uint8_t* base;
  std::wstring path;
  pe::Version version;
  bool patched = false;
  unsigned max_generated = 0;  // per rendered frame, 0 if unknown
  PatchSet limit, pacing;
  std::string pacing_result;
};

// Guards the two lists. Windows calls OnDllEvent while holding its loader lock, so
// code that holds this lock must not call anything that loads or looks up a DLL.
SRWLOCK g_lock = SRWLOCK_INIT;
std::vector<std::unique_ptr<LoadedProvider>> g_providers;
std::vector<std::unique_ptr<LoadedPlugin>> g_plugins;

std::atomic<bool> g_unlocked{false};             // at least one provider is patched
std::atomic<unsigned> g_plugin_max{0};           // max_generated of the plugin in use
std::atomic<bool> g_supported_gpu{true};
std::atomic<bool> g_hooked{false};
std::atomic<bool> g_wrapped{false};              // the game has asked for slDLSSGSetOptions
std::atomic<int> g_game_mode{-1};                // last sl::DLSSGMode the game set
std::atomic<unsigned> g_game_generated{0};       // what the game asked for
std::atomic<unsigned> g_sent_generated{0};       // what Streamline was given
std::atomic<int> g_last_result{0};
std::atomic<unsigned> g_refused{0};              // the last count Streamline turned down
std::atomic<bool> g_d3d12{false};
std::atomic<bool> g_vulkan{false};
std::atomic<bool> g_sends_hud{false};            // the game tags a HUD-less or UI image
std::atomic<bool> g_hud_mismatch{false};
std::atomic<hud::Bits> g_hud_bits{hud::Bits::kUnknown};
std::atomic<hud::Bits> g_screen_bits{hud::Bits::kUnknown};
SRWLOCK g_screens_lock = SRWLOCK_INIT;
hud::Screens g_screens;
std::string g_gpu_name;

std::string Narrow(const std::wstring& text) {
  const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size, nullptr, nullptr);
  return out;
}

void Log(reshade::log::level level, const std::string& text) { reshade::log::message(level, text.c_str()); }
void Info(const std::string& text) { Log(reshade::log::level::info, text); }
void Warn(const std::string& text) { Log(reshade::log::level::warning, text); }

// ---------------------------------------------------------------- multiplier

using SetOptionsFn = PFun_slDLSSGSetOptions*;
std::atomic<SetOptionsFn> g_real_set_options{nullptr};
PFun_slGetFeatureFunction* g_real_get_feature_function = nullptr;

unsigned WantedGenerated(const sl::DLSSGOptions& options) {
  const unsigned multiplier = g_settings.multiplier.load();
  const bool fixed = options.mode == sl::DLSSGMode::eOn || options.mode == sl::DLSSGMode::eAuto;
  if (multiplier < 2 || !fixed) return options.numFramesToGenerate;
  unsigned wanted = multiplier - 1;
  if (const unsigned max = g_plugin_max.load(); max != 0) wanted = (std::min)(wanted, max);
  if (wanted > 1 && !g_unlocked.load()) return options.numFramesToGenerate;
  return wanted;
}

sl::Result SetOptions(const sl::ViewportHandle& viewport, const sl::DLSSGOptions& options) {
  const auto real = g_real_set_options.load();
  const unsigned asked = options.numFramesToGenerate;
  const unsigned wanted = WantedGenerated(options);

  // The struct belongs to the game and its size depends on the game's SDK version,
  // so change the field in place and put it back instead of copying the struct.
  auto& count = const_cast<sl::DLSSGOptions&>(options).numFramesToGenerate;
  unsigned sent = wanted;
  count = wanted;
  sl::Result result = real(viewport, options);
  count = asked;
  if (result != sl::Result::eOk && wanted != asked) {
    if (g_refused.exchange(wanted) != wanted) {
      Warn("Streamline refused " + std::to_string(wanted + 1) + "x (result " + std::to_string(static_cast<int>(result)) +
           "). Using the game's own " + std::to_string(asked + 1) + "x.");
    }
    sent = asked;
    result = real(viewport, options);
  } else if (result == sl::Result::eOk) {
    g_refused = 0;
  }

  const int mode = static_cast<int>(options.mode);
  const bool changed = g_game_mode.exchange(mode) != mode;
  const bool asked_changed = g_game_generated.exchange(asked) != asked;
  const bool sent_changed = g_sent_generated.exchange(sent) != sent;
  const bool result_changed = g_last_result.exchange(static_cast<int>(result)) != static_cast<int>(result);
  if (changed || asked_changed || sent_changed || result_changed) {
    Info("Frame generation mode " + std::to_string(mode) + ": the game asked for " + std::to_string(asked + 1) +
         "x, Streamline got " + std::to_string(sent + 1) + "x (result " + std::to_string(static_cast<int>(result)) + ").");
  }
  return result;
}

// A game can load two plugins, its own and one the driver downloaded. The one in
// use is the one slDLSSGSetOptions belongs to. Call with g_lock held.
void UpdatePluginMax() {
  const auto function = reinterpret_cast<uint64_t>(g_real_set_options.load());
  unsigned lowest = 0;
  for (const auto& plugin : g_plugins) {
    if (plugin->max_generated == 0) continue;
    if (const auto image = pe::Open(plugin->base); image && image->Contains(function)) {
      g_plugin_max = plugin->max_generated;
      return;
    }
    if (lowest == 0 || plugin->max_generated < lowest) lowest = plugin->max_generated;
  }
  g_plugin_max = lowest;
}

// Games don't import slDLSSGSetOptions. They ask Streamline for its address, which
// is where this swaps in SetOptions.
sl::Result GetFeatureFunction(sl::Feature feature, const char* name, void*& function) {
  const sl::Result result = g_real_get_feature_function(feature, name, function);
  if (result != sl::Result::eOk || feature != sl::kFeatureDLSS_G || name == nullptr || function == nullptr) return result;
  if (std::strcmp(name, "slDLSSGSetOptions") != 0) return result;
  g_real_set_options = reinterpret_cast<SetOptionsFn>(function);
  AcquireSRWLockShared(&g_lock);
  UpdatePluginMax();
  ReleaseSRWLockShared(&g_lock);
  function = reinterpret_cast<void*>(&SetOptions);
  if (!g_wrapped.exchange(true)) Info("The game is using Streamline frame generation. The multiplier can be overridden.");
  return result;
}

// ---------------------------------------------------------------- game images

// Same as PFun_slSetTag, which the SDK marks as deprecated. Games still use it.
using SetTagFn = sl::Result(const sl::ViewportHandle&, const sl::ResourceTag*, uint32_t, sl::CommandBuffer*);
SetTagFn* g_real_set_tag = nullptr;
PFun_slSetTagForFrame* g_real_set_tag_for_frame = nullptr;

const char* ImageName(sl::BufferType type) {
  switch (type) {
    case sl::kBufferTypeDepth:           return "depth";
    case sl::kBufferTypeMotionVectors:   return "motion vectors";
    case sl::kBufferTypeHUDLessColor:    return "HUD-less color";
    case sl::kBufferTypeUIColorAndAlpha: return "UI color and alpha";
    case sl::kBufferTypeUIAlpha:         return "UI alpha";
    case sl::kBufferTypeBackbuffer:      return "back buffer";
    default:                             return nullptr;
  }
}

bool IsHudImage(sl::BufferType type) {
  return type == sl::kBufferTypeHUDLessColor || type == sl::kBufferTypeUIColorAndAlpha || type == sl::kBufferTypeUIAlpha;
}

bool Describe(const sl::Resource& image, uint32_t& format, hud::Picture& out) {
  if (g_vulkan.load()) {
    format = image.nativeFormat;
    out = {image.width, image.height, hud::FromVulkan(format)};
    return format != 0;
  }
  // Only Vulkan needs a view. If there is one, native may be a VkImage, and calling
  // it as a COM object would crash.
  if (!g_d3d12.load() || image.view != nullptr) return false;
  ID3D12Resource* resource = nullptr;
  if (FAILED(static_cast<IUnknown*>(image.native)->QueryInterface(IID_PPV_ARGS(&resource)))) return false;
  const D3D12_RESOURCE_DESC desc = resource->GetDesc();
  resource->Release();
  format = static_cast<uint32_t>(desc.Format);
  out = {static_cast<uint32_t>(desc.Width), desc.Height, hud::FromDxgi(format)};
  return true;
}

// Logs each kind of image the first time the game sends it and when it changes.
void LogImage(sl::BufferType type, uint32_t format, const hud::Picture& picture) {
  static std::array<std::atomic<uint64_t>, 128> last{};
  static std::atomic<int> lines{0};
  if (type >= last.size()) return;
  const uint64_t key = static_cast<uint64_t>(picture.width) << 48 | static_cast<uint64_t>(picture.height & 0xFFFF) << 32 | format;
  if (last[type].exchange(key) == key || lines.fetch_add(1) >= 40) return;
  Info("The game sent " + std::string(ImageName(type)) + ": " + std::to_string(picture.width) + "x" +
       std::to_string(picture.height) + (g_vulkan.load() ? ", Vulkan format " : ", DXGI format ") + std::to_string(format) + ".");
}

void CompareToScreen(const hud::Picture& image) {
  AcquireSRWLockShared(&g_screens_lock);
  const hud::Bits screen = g_screens.For(image);
  ReleaseSRWLockShared(&g_screens_lock);
  const bool image_changed = g_hud_bits.exchange(image.bits) != image.bits;
  const bool screen_changed = g_screen_bits.exchange(screen) != screen;
  const bool mismatch = hud::Mismatch(image.bits, screen);
  g_hud_mismatch = mismatch;
  static std::atomic<int> lines{0};
  if ((image_changed || screen_changed) && lines.fetch_add(1) < 20) {
    Info(std::string("The HUD-less image is ") + hud::Name(image.bits) + " and the final picture is " + hud::Name(screen) +
         (mismatch ? ". They don't match." : "."));
  }
}

// Calls send with the game's tags, or with a copy that has the HUD images removed.
template <typename Send>
sl::Result SendTags(const sl::ResourceTag* tags, uint32_t count, Send send) {
  if (tags == nullptr) return send(tags);
  bool hud = false;
  for (uint32_t i = 0; i < count; ++i) {
    if (tags[i].resource == nullptr || tags[i].resource->native == nullptr) continue;
    uint32_t format = 0;
    hud::Picture picture;
    if (ImageName(tags[i].type) != nullptr && Describe(*tags[i].resource, format, picture)) {
      LogImage(tags[i].type, format, picture);
      if (tags[i].type == sl::kBufferTypeHUDLessColor) CompareToScreen(picture);
    }
    hud = hud || IsHudImage(tags[i].type);
  }
  if (hud) g_sends_hud = true;
  if (!hud || !hud::ShouldIgnore(g_settings.hud_mode.load(), g_hud_mismatch.load())) return send(tags);

  std::vector<sl::ResourceTag> kept(tags, tags + count);
  for (auto& tag : kept) {
    // Streamline takes a null resource to mean the game no longer has this image.
    if (IsHudImage(tag.type)) tag.resource = nullptr;
  }
  return send(kept.data());
}

sl::Result SetTag(const sl::ViewportHandle& viewport, const sl::ResourceTag* tags, uint32_t count, sl::CommandBuffer* commands) {
  return SendTags(tags, count, [&](const sl::ResourceTag* sent) { return g_real_set_tag(viewport, sent, count, commands); });
}

sl::Result SetTagForFrame(const sl::FrameToken& frame, const sl::ViewportHandle& viewport, const sl::ResourceTag* tags,
                          uint32_t count, sl::CommandBuffer* commands) {
  return SendTags(tags, count,
                  [&](const sl::ResourceTag* sent) { return g_real_set_tag_for_frame(frame, viewport, sent, count, commands); });
}

template <typename Function>
bool Hook(void* target, Function* replacement, Function*& real) {
  return target != nullptr &&
         MH_CreateHook(target, reinterpret_cast<void*>(replacement), reinterpret_cast<void**>(&real)) == MH_OK &&
         MH_EnableHook(target) == MH_OK;
}

void HookInterposer(const pe::Image& image) {
  void* target = image.Export("slGetFeatureFunction");
  if (target == nullptr || image.Export("slInit") == nullptr || g_hooked.exchange(true)) return;
  // Keep the DLL loaded, because the hook lives in its code.
  HMODULE pinned = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                     reinterpret_cast<LPCWSTR>(image.base), &pinned);
  const MH_STATUS init = MH_Initialize();
  if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
      !Hook(target, &GetFeatureFunction, g_real_get_feature_function)) {
    Warn("Couldn't hook Streamline. The multiplier override won't work.");
    return;
  }
  // Older versions of Streamline only have slSetTag.
  const bool tag = Hook(image.Export("slSetTag"), &SetTag, g_real_set_tag);
  const bool tag_for_frame = Hook(image.Export("slSetTagForFrame"), &SetTagForFrame, g_real_set_tag_for_frame);
  if (!tag && !tag_for_frame) Warn("Couldn't hook Streamline's image tags. Ignoring the HUD images won't work.");
  Info("Hooked Streamline " + image.FileVersion().Text() + ".");
}

// ---------------------------------------------------------------- finding DLLs

// Patches the plugins once a provider is unlocked. Without the unlock, raising the
// plugin's limit would let games ask for frames that never get generated.
void PatchPlugins(std::vector<std::string>& messages) {
  if (!g_unlocked.load()) return;
  for (auto& plugin : g_plugins) {
    if (plugin->patched) continue;
    plugin->patched = true;
    const auto image = pe::Open(plugin->base);
    if (!image) continue;
    const std::string name = "Streamline frame generation plugin " + plugin->version.Text();
    if (plugin->version.Known() && plugin->version.Before(2, 7)) {
      // Forcing 3x crashed these in Ghost of Tsushima (2.4) and Horizon Zero Dawn
      // Remastered (2.2), according to mavismmg.
      plugin->max_generated = 1;
      messages.push_back(name + " is older than 2.7 and can't go above 2x.");
    } else {
      plugin->max_generated = unlock::PatchPluginLimit(*image, plugin->limit);
      messages.push_back(name + (plugin->max_generated != 0
                                     ? " allows up to " + std::to_string(plugin->max_generated + 1) + "x."
                                     : ": its frame limit wasn't found, so it was left alone."));
    }
    if (g_settings.software_pacing.load()) {
      std::string why;
      plugin->pacing_result = unlock::PatchPluginPacing(*image, plugin->pacing, why) ? "on" : "not applied: " + why;
      messages.push_back("Software pacing " + plugin->pacing_result + ".");
    }
  }
  UpdatePluginMax();
}

void Inspect(void* module, const std::wstring& path, bool early) {
  const auto image = pe::Open(module);
  if (!image) return;
  HookInterposer(*image);

  const bool provider = unlock::IsProvider(*image);
  if ((!provider && !unlock::IsPlugin(*image)) || !g_supported_gpu.load()) return;

  std::vector<std::string> messages;
  bool good = true;
  AcquireSRWLockExclusive(&g_lock);
  if (provider) {
    const bool seen = std::any_of(g_providers.begin(), g_providers.end(), [&](auto& p) { return p->base == image->base; });
    if (!seen) {
      auto loaded = std::make_unique<LoadedProvider>();
      loaded->base = image->base;
      loaded->path = path;
      loaded->version = image->FileVersion();
      loaded->early = early;
      unlock::PatchProvider(*image, static_cast<timing::Method>(g_settings.timing_method.load()), loaded->result);
      good = loaded->result.state == unlock::Provider::State::kPatched;
      if (good) g_unlocked = true;
      messages.push_back(std::string(good ? "Unlocked" : "Left alone") + " DLSS Frame Generation " + loaded->version.Text() +
                         " (" + loaded->result.detail + (early ? "" : "; it was loaded before this addon") + "): " + Narrow(path));
      g_providers.push_back(std::move(loaded));
    }
  } else {
    const bool seen = std::any_of(g_plugins.begin(), g_plugins.end(), [&](auto& p) { return p->base == image->base; });
    if (!seen) {
      auto loaded = std::make_unique<LoadedPlugin>();
      loaded->base = image->base;
      loaded->path = path;
      loaded->version = image->FileVersion();
      g_plugins.push_back(std::move(loaded));
      messages.push_back("Found the Streamline plugin: " + Narrow(path));
    }
  }
  PatchPlugins(messages);
  ReleaseSRWLockExclusive(&g_lock);
  for (const auto& message : messages) good ? Info(message) : Warn(message);
}

void Forget(void* module) {
  AcquireSRWLockExclusive(&g_lock);
  // Its memory is going away, so there is nothing to restore. The replacement
  // kernel stays allocated in case the driver still has a pointer to it.
  for (auto& provider : g_providers) {
    if (provider->base == module) (void)provider->result.fatbin.release();
  }
  std::erase_if(g_providers, [&](auto& p) { return p->base == module; });
  std::erase_if(g_plugins, [&](auto& p) { return p->base == module; });
  g_unlocked = std::any_of(g_providers.begin(), g_providers.end(),
                           [](auto& p) { return p->result.state == unlock::Provider::State::kPatched; });
  ReleaseSRWLockExclusive(&g_lock);
}

// Not in the SDK headers. Documented as LdrRegisterDllNotification.
struct DllEvent {
  ULONG flags;
  const UNICODE_STRING* full_name;
  const UNICODE_STRING* base_name;
  void* base;
  ULONG size;
};
constexpr ULONG kDllLoaded = 1;

// Runs after Windows maps a DLL and before the DLL's own code does. NGX reads the
// frame limit within milliseconds of loading the provider, so later is too late.
void CALLBACK OnDllEvent(ULONG reason, const DllEvent* event, void*) {
  if (reason == kDllLoaded) {
    Inspect(event->base, std::wstring(event->full_name->Buffer, event->full_name->Length / sizeof(wchar_t)), true);
  } else {
    Forget(event->base);
  }
}

void WatchDlls() {
  using Register = NTSTATUS(NTAPI*)(ULONG, decltype(&OnDllEvent), void*, void**);
  const auto start = reinterpret_cast<Register>(
      reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrRegisterDllNotification")));
  void* cookie = nullptr;
  if (start == nullptr || start(0, &OnDllEvent, nullptr, &cookie) != 0) Warn("Couldn't watch for new DLLs.");
}

void InspectLoadedDlls() {
  std::vector<HMODULE> modules(2048);
  DWORD bytes = 0;
  if (!K32EnumProcessModules(GetCurrentProcess(), modules.data(), static_cast<DWORD>(modules.size() * sizeof(HMODULE)), &bytes)) return;
  modules.resize((std::min)(modules.size(), bytes / sizeof(HMODULE)));
  for (const HMODULE module : modules) {
    std::array<wchar_t, 1024> path{};
    const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    Inspect(module, std::wstring(path.data(), length), false);
  }
}

// PCI device ids of the RTX 40 family (AD102 to AD107) are 0x2600 to 0x28FF.
void CheckGpu() {
  bool nvidia = false, rtx40 = false;
  DISPLAY_DEVICEW device = {sizeof(device)};
  for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i, device.cb = sizeof(device)) {
    const std::wstring id = device.DeviceID;
    const size_t at = id.find(L"VEN_10DE&DEV_");
    if (at == std::wstring::npos) continue;
    const unsigned long number = std::wcstoul(id.substr(at + 13, 4).c_str(), nullptr, 16);
    const bool match = number >= 0x2600 && number <= 0x28FF;
    if (g_gpu_name.empty() || match) g_gpu_name = Narrow(device.DeviceString);
    nvidia = true;
    rtx40 = rtx40 || match;
  }
  // Some laptops don't list the NVIDIA GPU here, so finding none proves nothing.
  g_supported_gpu = rtx40 || !nvidia;
}

// ---------------------------------------------------------------- panel

void Combo(const char* label, std::atomic<unsigned>& value) {
  const unsigned current = value.load();
  const std::string preview = current < 2 ? "Game's choice" : std::to_string(current) + "x";
  if (!ImGui::BeginCombo(label, preview.c_str())) return;
  for (unsigned option = 1; option <= kMaxMultiplier; ++option) {
    const std::string text = option < 2 ? "Game's choice" : std::to_string(option) + "x";
    if (ImGui::Selectable(text.c_str(), option == (std::max)(current, 1u))) {
      value = option < 2 ? 0 : option;
      reshade::set_config_value(nullptr, kSection, "Multiplier", value.load());
    }
  }
  ImGui::EndCombo();
}

void DrawPanel(reshade::api::effect_runtime*) {
  if (!g_supported_gpu.load()) {
    ImGui::TextWrapped("This only works on GeForce RTX 40 cards. Found: %s. Nothing was changed.", g_gpu_name.c_str());
    return;
  }

  Combo("Multiplier", g_settings.multiplier);
  const int mode = g_game_mode.load();
  if (mode < 0) {
    ImGui::TextWrapped(g_wrapped.load() ? "The game hasn't turned frame generation on yet."
                                        : "The game hasn't started Streamline frame generation yet.");
  } else if (mode == static_cast<int>(sl::DLSSGMode::eOff)) {
    ImGui::TextUnformatted("Frame generation is off in the game.");
  } else {
    ImGui::Text("The game asked for %ux. Streamline got %ux.", g_game_generated.load() + 1, g_sent_generated.load() + 1);
    if (g_last_result.load() != 0) ImGui::Text("Streamline returned error %d.", g_last_result.load());
  }
  if (const unsigned refused = g_refused.load(); refused != 0) ImGui::Text("Streamline refused %ux.", refused + 1);
  ImGui::TextDisabled("If a change does nothing, turn frame generation off and on in the game.");

  ImGui::SeparatorText("Fixes");
  int hud_mode = static_cast<int>(g_settings.hud_mode.load());
  if (ImGui::Combo("HUD images", &hud_mode, "Automatic\0Use\0Ignore\0")) {
    g_settings.hud_mode = static_cast<hud::Mode>(hud_mode);
    reshade::set_config_value(nullptr, kSection, "HudImages", hud_mode);
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Try Ignore if moving objects have outlines, and Use if the HUD smears.\n"
                      "Automatic ignores them when an HDR mod has made them differ from the final picture.");
  }
  if (!g_sends_hud.load()) {
    ImGui::TextDisabled("The game hasn't sent any HUD images.");
  } else {
    const bool ignored = hud::ShouldIgnore(g_settings.hud_mode.load(), g_hud_mismatch.load());
    ImGui::TextDisabled("%s. The HUD-less image is %s and the final picture is %s.", ignored ? "Ignored" : "Used",
                        hud::Name(g_hud_bits.load()), hud::Name(g_screen_bits.load()));
  }

  ImGui::SeparatorText("DLLs");
  AcquireSRWLockShared(&g_lock);
  if (g_providers.empty()) ImGui::TextUnformatted("No DLSS Frame Generation DLL loaded yet.");
  for (const auto& provider : g_providers) {
    const bool good = provider->result.state == unlock::Provider::State::kPatched;
    ImGui::TextWrapped("%s: DLSS Frame Generation %s, %s", good ? "Unlocked" : "Left alone", provider->version.Text().c_str(),
                       provider->result.detail.c_str());
    if (good && !provider->early) ImGui::TextWrapped("  Loaded before this addon, so the game may still show 2x as its limit.");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Narrow(provider->path).c_str());
  }
  for (const auto& plugin : g_plugins) {
    ImGui::TextWrapped("Streamline plugin %s%s", plugin->version.Text().c_str(),
                       plugin->max_generated == 0 ? "" : (", up to " + std::to_string(plugin->max_generated + 1) + "x").c_str());
    if (!plugin->pacing_result.empty()) ImGui::TextWrapped("  Software pacing %s", plugin->pacing_result.c_str());
  }
  ReleaseSRWLockShared(&g_lock);

  ImGui::SeparatorText("After a restart");
  bool pacing = g_settings.software_pacing.load();
  if (ImGui::Checkbox("Software pacing", &pacing)) {
    g_settings.software_pacing = pacing;
    reshade::set_config_value(nullptr, kSection, "SoftwarePacing", pacing);
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Try this only if the picture freezes at 3x or higher.");
  int method = g_settings.timing_method.load();
  if (ImGui::Combo("Timing fix", &method, "Automatic\0Edited RTX 40 kernel\0RTX 50 kernel\0")) {
    g_settings.timing_method = method;
    reshade::set_config_value(nullptr, kSection, "TimingFix", method);
  }
}

void OnInitDevice(reshade::api::device* device) {
  if (device->get_api() == reshade::api::device_api::d3d12) g_d3d12 = true;
  if (device->get_api() == reshade::api::device_api::vulkan) g_vulkan = true;
}

void OnInitSwapchain(reshade::api::swapchain* swapchain, bool) {
  const auto desc = swapchain->get_device()->get_resource_desc(swapchain->get_back_buffer(0));
  AcquireSRWLockExclusive(&g_screens_lock);
  g_screens.Set(swapchain, {desc.texture.width, desc.texture.height, hud::FromDxgi(static_cast<uint32_t>(desc.texture.format))});
  ReleaseSRWLockExclusive(&g_screens_lock);
}

void OnDestroySwapchain(reshade::api::swapchain* swapchain, bool) {
  AcquireSRWLockExclusive(&g_screens_lock);
  g_screens.Remove(swapchain);
  ReleaseSRWLockExclusive(&g_screens_lock);
}

void LoadSettings() {
  unsigned multiplier = 0;
  if (reshade::get_config_value(nullptr, kSection, "Multiplier", multiplier) && multiplier >= 2 && multiplier <= kMaxMultiplier) {
    g_settings.multiplier = multiplier;
  }
  bool pacing = false;
  if (reshade::get_config_value(nullptr, kSection, "SoftwarePacing", pacing)) g_settings.software_pacing = pacing;
  int hud_mode = 0;
  if (reshade::get_config_value(nullptr, kSection, "HudImages", hud_mode) && hud_mode >= 0 && hud_mode <= 2) {
    g_settings.hud_mode = static_cast<hud::Mode>(hud_mode);
  }
  int method = 0;
  if (reshade::get_config_value(nullptr, kSection, "TimingFix", method) && method >= 0 && method <= 2) {
    g_settings.timing_method = method;
  }
}

}  // namespace

// ReShade can unload its addons and load them again when a game creates a
// temporary graphics device, and as a Vulkan layer it can be unloaded itself.
// NVIDIA's DLLs hold pointers into this addon, so both stay loaded for good and
// only the ReShade registration comes and goes.
extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon, HMODULE reshade_module) {
  if (!reshade::register_addon(addon, reshade_module)) return false;
  // A title gives it a tab of its own instead of a place under the addon's checkbox.
  reshade::register_overlay(kTabTitle, &DrawPanel);
  reshade::register_event<reshade::addon_event::init_device>(&OnInitDevice);
  reshade::register_event<reshade::addon_event::init_swapchain>(&OnInitSwapchain);
  reshade::register_event<reshade::addon_event::destroy_swapchain>(&OnDestroySwapchain);

  static bool started = false;
  if (started) return true;
  started = true;
  for (const HMODULE module : {addon, reshade_module}) {
    HMODULE pinned = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       reinterpret_cast<LPCWSTR>(module), &pinned);
  }
  LoadSettings();
  CheckGpu();
  if (!g_supported_gpu.load()) {
    Warn("This only works on GeForce RTX 40 cards. Found: " + g_gpu_name + ". Nothing will be changed.");
    return true;
  }
  WatchDlls();
  InspectLoadedDlls();
  return true;
}

extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon, HMODULE reshade_module) {
  reshade::unregister_event<reshade::addon_event::init_device>(&OnInitDevice);
  reshade::unregister_event<reshade::addon_event::destroy_swapchain>(&OnDestroySwapchain);
  reshade::unregister_event<reshade::addon_event::init_swapchain>(&OnInitSwapchain);
  reshade::unregister_overlay(kTabTitle, &DrawPanel);
  reshade::unregister_addon(addon, reshade_module);
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, void*) {
  if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(module);
  return TRUE;
}
