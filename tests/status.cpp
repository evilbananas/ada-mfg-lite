// Checks what the tab and the on-screen stats say in each situation. It needs no DLLs:
// status.exe
#include <windows.h>

#include <cstdio>
#include <functional>

#include <sl.h>
#include <sl_dlss_g.h>

#include <imgui.h>

#include "../src/stats.hpp"
#include "../src/status.hpp"

using panel::Tone;
using sl::DLSSGMode;
using status::DynamicProblem;
using status::Now;
using State = unlock::Provider::State;

namespace {
int g_failures = 0;

// A game that asked for 2x and got what the setting says, with everything up to date.
Now Working(unsigned setting) {
  Now now;
  now.started = now.provider = now.plugin = now.plugin_patched = now.plugin_has_dynamic = true;
  now.provider_state = State::kPatched;
  now.plugin_max = 5;
  now.setting = now.applied = setting;
  now.asked = now.sent = {DLSSGMode::eOn, 1};
  if (setting == status::kDynamic) now.sent.mode = DLSSGMode::eDynamic;
  if (setting > status::kDynamic) now.sent.generated = setting - 1;
  return now;
}

void Expect(const char* what, const std::string& got, const std::string& wanted) {
  const bool ok = got == wanted;
  if (!ok) ++g_failures;
  std::printf("%s: %s%s\n", what, got.c_str(), ok ? "" : ("  WRONG, expected: " + wanted).c_str());
}

void Check(const char* what, unsigned setting, const std::function<void(Now&)>& change, const char* headline, const char* detail,
           Tone tone) {
  Now now = Working(setting);
  change(now);
  const panel::Summary summary = status::Summarize(now);
  Expect(what, summary.headline + " | " + summary.detail, std::string(headline) + " | " + detail);
  if (summary.tone != tone) ++g_failures, std::printf("  WRONG color\n");
}

// What the stats say after a few seconds of a steady real fps. first is where the
// totals start.
std::string Stats(double real_fps, unsigned multiplier, bool generating, uint32_t first = 0) {
  stats::Meter meter;
  for (int frame = 0; frame < static_cast<int>(3 * real_fps); ++frame) {
    for (unsigned shown = 0; shown < multiplier; ++shown) {
      // Generated frames are presented in a burst, not evenly.
      meter.Add(100 + frame / real_fps + shown * 0.0001, first + frame * multiplier + shown, first + frame);
    }
  }
  return stats::Line(meter.Now(), generating, false);
}
}  // namespace

int main() {
  const auto nothing = [](Now&) {};
  const auto blocked = [](DynamicProblem problem) {
    return [problem](Now& now) { now.sent = now.asked, now.dynamic_problem = problem; };
  };

  Check("game's choice", 0, nothing, "Running at 2x", "Using the game's own setting.", Tone::kGood);
  Check("same", 2, nothing, "Running at 2x", "Same as the game asked for.", Tone::kGood);
  Check("6x", 6, nothing, "Running at 6x", "The game asked for 2x.", Tone::kGood);
  Check("Dynamic", 1, nothing, "Running in Dynamic", "The game asked for 2x.", Tone::kGood);
  Check("Dynamic at 4x", 1, [](Now& now) { now.shown = 4; }, "Running at 4x (Dynamic)", "The game asked for 2x.", Tone::kGood);
  Check("measured at 3x", 4, [](Now& now) { now.shown = 3; }, "Running at 3x", "The game asked for 2x.", Tone::kGood);
  Check("paused", 4, [](Now& now) { now.shown = 1; }, "Frame generation is paused",
        "It's set to 4x, but no generated frames are being shown.", Tone::kPlain);
  Check("paused in Dynamic", 1, [](Now& now) { now.shown = 1; }, "Frame generation is paused",
        "It's set to Dynamic, but no generated frames are being shown.", Tone::kPlain);
  Check("not started", 4, [](Now& now) { now = {}; now.setting = 4; }, "Waiting for the game",
        "Turn on frame generation in the game's settings.", Tone::kPlain);
  Check("off", 4, [](Now& now) { now.asked.mode = now.sent.mode = DLSSGMode::eOff; }, "Frame generation is off",
        "Turn it on in the game's settings.", Tone::kPlain);
  Check("error", 4, [](Now& now) { now.error = 5; }, "Frame generation failed",
        "Streamline returned error 5. Try turning frame generation off and on in the game.", Tone::kProblem);
  Check("just changed to 6x", 2, [](Now& now) { now.setting = 6; }, "Running at 2x",
        "To change to 6x, turn frame generation off and on in the game.", Tone::kProblem);
  Check("just changed to game's choice", 4, [](Now& now) { now.setting = 0; }, "Running at 4x",
        "To change to the game's choice, turn frame generation off and on in the game.", Tone::kProblem);
  Check("6x with a 4x Streamline", 6, [](Now& now) { now.plugin_max = 3, now.sent.generated = 3; }, "Running at 4x, not 6x",
        "This game's Streamline stops at 4x. For 6x, update it to 2.14.16 or newer.", Tone::kProblem);
  Check("6x with a 2x Streamline", 6, [](Now& now) { now.plugin_max = 1, now.sent.generated = 1; }, "Running at 2x, not 6x",
        "This game's Streamline stops at 2x. For 6x, update it to 2.14.16 or newer.", Tone::kProblem);
  Check("6x refused", 6, [](Now& now) { now.refused = true, now.sent = now.asked; }, "Running at 2x, not 6x",
        "Streamline refused the override. Pick a lower multiplier.", Tone::kProblem);
  Check("6x before the unlock", 6, [](Now& now) { now.provider = false, now.sent = now.asked; }, "Running at 2x, not 6x",
        "Frame Generation isn't unlocked yet. Turn frame generation off and on in the game.", Tone::kProblem);
  Check("Dynamic on old Streamline", 1, blocked(DynamicProblem::kOldStreamline), "Running at 2x, not Dynamic",
        "This game's Streamline doesn't have Dynamic. Update it to 2.14.16 or newer.", Tone::kProblem);
  Check("Dynamic on Vulkan", 1, blocked(DynamicProblem::kVulkan), "Running at 2x, not Dynamic",
        "Dynamic only works in DirectX 12 games, and this one uses Vulkan. Pick a fixed multiplier instead.", Tone::kProblem);
  Check("Dynamic not supported", 1, blocked(DynamicProblem::kUnsupported), "Running at 2x, not Dynamic",
        "Streamline says Dynamic isn't supported here. Pick a fixed multiplier instead.", Tone::kProblem);
  Check("Dynamic refused", 1, blocked(DynamicProblem::kRefused), "Running at 2x, not Dynamic",
        "Streamline refused Dynamic. Pick a fixed multiplier instead.", Tone::kProblem);
  Check("too old", 4, [](Now& now) { now.provider_state = State::kTooOld; }, "Not unlocked",
        "Frame Generation is too old. In the NVIDIA App, set DLSS Override - Frame Generation to Latest, then restart the game.",
        Tone::kProblem);
  Check("another mod", 4, [](Now& now) { now.provider_state = State::kAlreadyPatched; }, "Not unlocked",
        "Another mod already changed Frame Generation. Remove it, then restart the game.", Tone::kProblem);

  Now now = Working(6);
  Expect("Streamline", status::PluginNote(now).text, "Up to 6x and Dynamic");
  now.vulkan = true;
  Expect("Streamline on Vulkan", status::PluginNote(now).text, "Up to 6x");
  now = Working(status::kDynamic);
  now.plugin_max = 3, now.plugin_has_dynamic = false;
  Expect("old Streamline, Dynamic", status::PluginNote(now).text, "Up to 4x, no Dynamic");
  now.unlocked_late = true;
  Expect("late", status::ProviderNote(now).text, "Unlocked late, may stop at 2x");
  Expect("pacing unchanged", status::PacingNote(false, false, "").text, "");
  Expect("pacing turned on", status::PacingNote(true, false, "").text, "Restart the game to turn this on.");
  Expect("pacing turned off", status::PacingNote(false, true, "").text, "Restart the game to turn this off.");
  Expect("pacing failed", status::PacingNote(true, true, "the pacing flag wasn't found").text,
         "Couldn't be turned on: the pacing flag wasn't found.");
  Expect("HUD images", status::HudNote(hud::Bits::k8, hud::Bits::k10).text, "8-bit, the final picture is 10-bit");

  Expect("stats at 4x", Stats(60, 4, true), "4x | 60 / 240 fps");
  Expect("stats, totals wrap around", Stats(60, 4, true, 0xFFFFFFFFu - 100), "4x | 60 / 240 fps");
  Expect("stats, no generated frames", Stats(60, 1, true), "1x | 60 / 60 fps");
  Expect("stats, frame generation off", Stats(60, 1, false), "60 fps");
  Expect("stats, too early", stats::Line(stats::Meter().Now(), true, false), "");
  Expect("stats, real frames unknown", stats::Line({0, 240, 0}, true, false), "240 fps");
  Expect("stats on Vulkan", stats::Line(stats::FromMultiplier({60, 60, 1}, 4), true, false), "4x | 60 / 240 fps");
  Expect("stats in Dynamic", stats::Line({60, 300, 5}, true, true), "5x (D) | 60 / 300 fps");
  for (unsigned multiplier = 2; multiplier <= 6; ++multiplier) {
    const std::string wanted = std::to_string(multiplier) + "x";
    for (double fps = 20; fps < 200; fps += 7.3) {
      const std::string got = Stats(fps, multiplier, true).substr(0, 2);
      if (got != wanted) Expect("stats at another fps", got, wanted);
    }
  }
  stats::Meter meter;
  for (uint32_t i = 0; i < 4; ++i) meter.Add(i * 0.5, i * 120, i * 30);
  meter.Add(10, 5000, 5000);
  Expect("stats after a long gap", stats::Line(meter.Now(), true, false), "");

  stats::FrameIds ids;
  unsigned frames = 0;
  // Two frames mixed together, then the numbers start again.
  for (const uint32_t id : {5000u, 5000u, 5001u, 5000u, 5001u, 5002u, 1u, 1u, 2u}) frames += ids.IsNew(id);
  Expect("frames counted", std::to_string(frames), "5");

  std::printf("%d failures\n", g_failures);
  return g_failures == 0 ? 0 : 1;
}
