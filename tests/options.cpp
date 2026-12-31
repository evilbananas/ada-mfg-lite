// Stands in for ReShade, Streamline and its frame generation plugin, and checks what
// the addon does to the multiplier and mode a game asks for:
// options.exe <ada-mfg-lite.addon64> <nvngx_dlssg DLL> [wrapped functions]
// Run it with Multiplier set to 0, 1 (Dynamic) and 2 to 6 in the environment.
// Wrapped functions is 1 to have slDLSSGSetOptions come from outside the plugin, the
// way RenoDX's DLSS Fix addon does it, or 2 for slDLSSGGetState as well.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <sl.h>
#include <sl_dlss_g.h>

#include "fake_reshade.hpp"

using sl::DLSSGMode;

namespace {
DLSSGMode g_mode = DLSSGMode::eOff;  // what the plugin was given last
unsigned g_generated = 0;
bool g_dynamic_supported = false, g_refuse_dynamic = false;
int g_state_calls = 0;
int g_wrapped = 0;

sl::Result SetOptions(const sl::ViewportHandle&, const sl::DLSSGOptions& options) {
  if (g_refuse_dynamic && options.mode == DLSSGMode::eDynamic) return sl::Result::eErrorInvalidParameter;
  g_mode = options.mode;
  g_generated = options.numFramesToGenerate;
  return sl::Result::eOk;
}
sl::Result GetState(const sl::ViewportHandle&, sl::DLSSGState& state, const sl::DLSSGOptions*) {
  ++g_state_calls;
  state.numFramesActuallyPresented = 4;
  state.bIsDynamicMFGSupported = g_dynamic_supported ? sl::Boolean::eTrue : sl::Boolean::eFalse;
  return sl::Result::eOk;
}

// Returns a function outside this program that jumps to the given one.
void* Wrap(void* function) {
  auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
  if (code == nullptr) return function;
  code[0] = 0x48, code[1] = 0xB8;  // mov rax, function
  std::memcpy(code + 2, &function, sizeof(function));
  code[10] = 0xFF, code[11] = 0xE0;  // jmp rax
  return code;
}
}  // namespace

// The addon recognizes the plugin by an export and these two names. This program is
// both the plugin and sl.interposer.dll.
API const char* const kPluginNames[] = {"slDLSSGSetOptions", "checkDynamicMFGSupport"};
API int FakeInit() { return 0; }
API void* FakeGetPluginFunction(const char*) { return nullptr; }
API __declspec(noinline) sl::Result FakeGetFeatureFunction(sl::Feature, const char* name, void*& function) {
  if (std::strcmp(name, "slDLSSGSetOptions") == 0) function = reinterpret_cast<void*>(&SetOptions);
  else if (std::strcmp(name, "slDLSSGGetState") == 0) function = reinterpret_cast<void*>(&GetState);
  else return sl::Result::eErrorInvalidParameter;
  if (g_wrapped >= (function == reinterpret_cast<void*>(&SetOptions) ? 1 : 2)) function = Wrap(function);
  return sl::Result::eOk;
}
#pragma comment(linker, "/export:slInit=FakeInit")
#pragma comment(linker, "/export:slGetPluginFunction=FakeGetPluginFunction")
#pragma comment(linker, "/export:slGetFeatureFunction=FakeGetFeatureFunction")

int wmain(int count, wchar_t** arguments) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (count < 3) return 2;
  if (count > 3) g_wrapped = _wtoi(arguments[3]);
  const HMODULE self = GetModuleHandleW(nullptr);
  const HMODULE addon = LoadLibraryW(arguments[1]);
  if (addon == nullptr) return std::printf("can't load the addon: %lu\n", GetLastError()), 1;
  const auto init = reinterpret_cast<bool (*)(HMODULE, HMODULE)>(reinterpret_cast<void*>(GetProcAddress(addon, "AddonInit")));
  if (!init(addon, self)) return std::printf("the addon didn't start\n"), 1;

  char setting[8] = {};
  size_t size = sizeof(setting);
  const unsigned multiplier =
      ReShadeGetConfigValue(nullptr, nullptr, "", "Multiplier", setting, &size) ? static_cast<unsigned>(std::atoi(setting)) : 0;

  using GetFunction = sl::Result (*)(sl::Feature, const char*, void*&);
  const auto get_function = reinterpret_cast<GetFunction>(reinterpret_cast<void*>(GetProcAddress(self, "slGetFeatureFunction")));
  void* function = nullptr;
  get_function(sl::kFeatureDLSS_G, "slDLSSGSetOptions", function);
  if (function == nullptr || function == reinterpret_cast<void*>(&SetOptions)) return std::printf("not hooked\n"), 1;
  const auto set_options = reinterpret_cast<PFun_slDLSSGSetOptions*>(function);

  int failures = 0;
  const auto expect = [&](const char* what, DLSSGMode asked, unsigned generated, DLSSGMode mode, unsigned sent) {
    sl::DLSSGOptions options;
    options.structVersion = 3;  // what Cyberpunk 2077's Streamline 2.7.1 uses
    options.mode = asked;
    options.numFramesToGenerate = generated;
    const bool ok = set_options(sl::ViewportHandle(0), options) == sl::Result::eOk && g_mode == mode && g_generated == sent &&
                    options.mode == asked && options.numFramesToGenerate == generated;
    if (!ok) ++failures;
    std::printf("%s: mode %u, %ux%s\n", what, static_cast<unsigned>(g_mode), g_generated + 1, ok ? "" : "  WRONG");
  };

  const bool dynamic = multiplier == 1, fixed = multiplier >= 2;
  const unsigned wanted = fixed ? multiplier - 1 : 1;
  g_dynamic_supported = true;
  expect("not unlocked, 2x", DLSSGMode::eOn, 1, DLSSGMode::eOn, 1);

  if (LoadLibraryW(arguments[2]) == nullptr) return std::printf("can't load the frame generation DLL: %lu\n", GetLastError()), 1;
  const auto on = dynamic ? DLSSGMode::eDynamic : DLSSGMode::eOn;
  g_dynamic_supported = false;
  expect("off", DLSSGMode::eOff, 1, DLSSGMode::eOff, 1);
  expect("on, Dynamic not supported", DLSSGMode::eOn, 1, DLSSGMode::eOn, wanted);
  g_dynamic_supported = true;
  expect("on", DLSSGMode::eOn, 1, on, wanted);
  expect("Auto", DLSSGMode::eAuto, 1, dynamic ? DLSSGMode::eDynamic : DLSSGMode::eAuto, wanted);
  expect("the game's own Dynamic", DLSSGMode::eDynamic, 1, fixed ? DLSSGMode::eOn : DLSSGMode::eDynamic, wanted);

  // The game's own calls to slDLSSGGetState have to get through, and while it makes
  // them the addon shouldn't add any.
  function = nullptr;
  get_function(sl::kFeatureDLSS_G, "slDLSSGGetState", function);
  const auto get_state = reinterpret_cast<PFun_slDLSSGGetState*>(function);
  sl::DLSSGState state;
  g_state_calls = 0;
  bool passed = function != nullptr && function != reinterpret_cast<void*>(&GetState) &&
                get_state(sl::ViewportHandle(0), state, nullptr) == sl::Result::eOk && state.numFramesActuallyPresented == 4;
  expect("on, after the game asked for the state", DLSSGMode::eOn, 1, on, wanted);
  passed = passed && g_state_calls == 1;
  if (!passed) ++failures;
  std::printf("the game's state call: %d in total%s\n", g_state_calls, passed ? "" : "  WRONG");

  g_refuse_dynamic = true;
  expect("on, Dynamic refused", DLSSGMode::eOn, 1, DLSSGMode::eOn, wanted);
  g_refuse_dynamic = false;
  expect("off again", DLSSGMode::eOff, 1, DLSSGMode::eOff, 1);
  std::printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}
