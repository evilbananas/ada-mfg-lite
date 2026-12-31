// Checks what the tab says in each situation. It needs no DLLs: status.exe
#include <windows.h>

#include <cstdio>
#include <functional>

#include <sl.h>
#include <sl_dlss_g.h>

#include <imgui.h>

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

  std::printf("%d failures\n", g_failures);
  return g_failures == 0 ? 0 : 1;
}
