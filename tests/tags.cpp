// Stands in for both ReShade and Streamline, and checks what the addon does to the
// images a game sends: tags.exe <ada-mfg-lite.addon64>
// Run it with HudImages set to 0, 1 and 2 in the environment. It also checks how the
// automatic settings for HUD images and software pacing decide.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <sl.h>

#include "../src/hud.hpp"
#include "../src/pacing.hpp"
#include "fake_reshade.hpp"

namespace {
std::vector<sl::ResourceTag> g_received;
sl::Result Receive(const sl::ResourceTag* tags, uint32_t count) {
  g_received.assign(tags, tags + count);
  return sl::Result::eOk;
}
struct Token : sl::FrameToken {
  operator uint32_t() const override { return 7; }
};
}  // namespace

// The addon looks these up by name. noinline and volatile keep them long enough to hook.
API __declspec(noinline) int FakeInit() { return 0; }
API __declspec(noinline) sl::Result FakeGetFeatureFunction(sl::Feature, const char*, void*&) { return sl::Result::eOk; }
API __declspec(noinline) sl::Result FakeSetTag(const sl::ViewportHandle&, const sl::ResourceTag* tags, uint32_t count, void*) {
  return Receive(tags, count);
}
API __declspec(noinline) sl::Result FakeSetTagForFrame(const sl::FrameToken&, const sl::ViewportHandle&, const sl::ResourceTag* tags,
                                                       uint32_t count, void*) {
  return Receive(tags, count);
}
#pragma comment(linker, "/export:slInit=FakeInit")
#pragma comment(linker, "/export:slGetFeatureFunction=FakeGetFeatureFunction")
#pragma comment(linker, "/export:slSetTag=FakeSetTag")
#pragma comment(linker, "/export:slSetTagForFrame=FakeSetTagForFrame")

int wmain(int count, wchar_t** arguments) {
  if (count < 2) return 2;
  const HMODULE self = GetModuleHandleW(nullptr);
  const HMODULE addon = LoadLibraryW(arguments[1]);
  if (addon == nullptr) return std::printf("can't load the addon: %lu\n", GetLastError()), 1;
  const auto init = reinterpret_cast<bool (*)(HMODULE, HMODULE)>(reinterpret_cast<void*>(GetProcAddress(addon, "AddonInit")));
  if (!init(addon, self)) return std::printf("the addon didn't start\n"), 1;

  char setting[8] = {};
  size_t size = sizeof(setting);
  const bool ignore = ReShadeGetConfigValue(nullptr, nullptr, "", "HudImages", setting, &size) && setting[0] == '2';

  int image = 0;
  sl::Resource resource(sl::ResourceType::eTex2d, &image);
  const sl::BufferType types[] = {sl::kBufferTypeDepth, sl::kBufferTypeHUDLessColor, sl::kBufferTypeMotionVectors,
                                  sl::kBufferTypeUIColorAndAlpha, sl::kBufferTypeUIAlpha};
  std::vector<sl::ResourceTag> sent;
  for (const auto type : types) sent.emplace_back(&resource, type, sl::ResourceLifecycle::eValidUntilPresent);

  using SetTag = sl::Result (*)(const sl::ViewportHandle&, const sl::ResourceTag*, uint32_t, void*);
  using SetTagForFrame = sl::Result (*)(const sl::FrameToken&, const sl::ViewportHandle&, const sl::ResourceTag*, uint32_t, void*);
  const auto set_tag = reinterpret_cast<SetTag>(reinterpret_cast<void*>(GetProcAddress(self, "slSetTag")));
  const auto set_tag_for_frame = reinterpret_cast<SetTagForFrame>(reinterpret_cast<void*>(GetProcAddress(self, "slSetTagForFrame")));

  int failures = 0;
  for (int round = 0; round < 2; ++round) {
    g_received.clear();
    const uint32_t total = static_cast<uint32_t>(sent.size());
    if (round == 0) set_tag(sl::ViewportHandle(0), sent.data(), total, nullptr);
    else set_tag_for_frame(Token(), sl::ViewportHandle(0), sent.data(), total, nullptr);
    if (g_received.size() != sent.size()) return std::printf("round %d: Streamline got %zu tags\n", round, g_received.size()), 1;
    for (size_t i = 0; i < sent.size(); ++i) {
      const bool hud = i == 1 || i >= 3;
      const bool right = g_received[i].type == types[i] && (g_received[i].resource == nullptr) == (hud && ignore) &&
                         sent[i].resource == &resource;
      if (!right) ++failures;
      std::printf("%s tag %u: %s%s\n", round == 0 ? "slSetTag" : "slSetTagForFrame", types[i],
                  g_received[i].resource == nullptr ? "removed" : "passed on", right ? "" : "  WRONG");
    }
  }

  using hud::Bits;
  const auto expect = [&](const char* what, bool right) {
    if (!right) ++failures;
    std::printf("%s: %s\n", what, right ? "ok" : "WRONG");
  };
  // Formats taken from the games' logs.
  const hud::Picture gta{2560, 1440, hud::FromDxgi(87)}, expedition{2560, 1440, hud::FromDxgi(24)};
  const hud::Picture hdr{2560, 1440, hud::FromDxgi(24)}, sdr{2560, 1440, hud::FromDxgi(28)}, small{16, 16, Bits::k8};
  int first = 0, second = 0;
  hud::Screens screens;
  const auto mismatch = [&](const hud::Picture& image) { return hud::Mismatch(image.bits, screens.For(image)); };
  expect("no screen yet, left alone", !mismatch(gta));
  screens.Set(&first, hdr);
  expect("GTA V with HDR mod, mismatch", mismatch(gta));
  expect("Expedition 33 with HDR mod, match", !mismatch(expedition));
  expect("another size with one screen, still compared", mismatch({1920, 1080, Bits::k8}));
  screens.Set(&second, small);
  expect("temporary small screen is skipped", mismatch(gta));
  screens.Set(&first, sdr);
  expect("GTA V without HDR mod, match", !mismatch(gta));
  screens.Remove(&first);
  screens.Remove(&second);
  expect("no screen left, left alone", !mismatch(gta));
  expect("unknown format, left alone", !hud::Mismatch(hud::FromDxgi(2), Bits::k10));
  expect("Vulkan 8-bit against 10-bit, mismatch", hud::Mismatch(hud::FromVulkan(44), hud::FromVulkan(64)));
  expect("Cyberpunk 2077's own HDR, float image on 10-bit, left alone", !hud::Mismatch(hud::FromDxgi(10), hud::FromDxgi(24)));
  expect("8-bit and 10-bit images on a float picture, mismatch",
         hud::Mismatch(Bits::k8, Bits::k16Float) && hud::Mismatch(Bits::k10, Bits::k16Float));
  expect("Automatic follows the mismatch",
         hud::ShouldIgnore(hud::Mode::kAuto, true) && !hud::ShouldIgnore(hud::Mode::kAuto, false));
  expect("Use and Ignore don't",
         !hud::ShouldIgnore(hud::Mode::kUse, true) && hud::ShouldIgnore(hud::Mode::kIgnore, false));

  using pacing::Mode;
  const wchar_t* doom = L"DOOMTheDarkAges.exe";
  expect("DOOM with 2.11.1, software pacing", pacing::Wanted(Mode::kAuto, doom, {2, 11, 1}));
  expect("DOOM with 2.14.1, software pacing", pacing::Wanted(Mode::kAuto, doom, {2, 14, 1}));
  expect("DOOM with 2.14.16, left alone", !pacing::Wanted(Mode::kAuto, doom, {2, 14, 16}));
  expect("DOOM with 2.15.0, left alone", !pacing::Wanted(Mode::kAuto, doom, {2, 15, 0}));
  expect("DOOM with an unknown version, left alone", !pacing::Wanted(Mode::kAuto, doom, {}));
  expect("DOOM's launcher and other games, left alone",
         !pacing::Wanted(Mode::kAuto, L"idTechLauncher.exe", {2, 11, 1}) &&
             !pacing::Wanted(Mode::kAuto, L"GTA5_Enhanced.exe", {2, 9, 1}));
  expect("On and Off ignore the game",
         pacing::Wanted(Mode::kOn, L"GTA5_Enhanced.exe", {2, 9, 1}) && !pacing::Wanted(Mode::kOff, doom, {2, 11, 1}));
  std::printf("%d failures\n", failures);
  return failures == 0 ? 0 : 1;
}
