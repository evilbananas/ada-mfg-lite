// Works out what the status section and the notes in the tab say. It only looks at
// the values it's given, so tests/status.cpp can check it without a game.
// Include sl.h and sl_dlss_g.h before this.
#pragma once

#include <string>

#include "hud.hpp"
#include "panel.hpp"
#include "unlock.hpp"

namespace status {

using panel::Tone;

// The multiplier settings that aren't a multiplier. The rest are 2 to 6.
constexpr unsigned kGamesChoice = 0, kDynamic = 1;
// The Streamline to update to. Older ones have the features too, but this is the
// version that was tested.
constexpr const char* kStreamline = "2.14.16 or newer";

struct Request {
  sl::DLSSGMode mode = sl::DLSSGMode::eOff;
  unsigned generated = 0;  // Streamline ignores this in Dynamic mode
  bool operator==(const Request&) const = default;
};

inline std::string Multiple(unsigned generated) { return std::to_string(generated + 1) + "x"; }
inline std::string Name(const Request& request) {
  return request.mode == sl::DLSSGMode::eDynamic ? "Dynamic" : Multiple(request.generated);
}

// Why Dynamic is wanted but isn't on.
enum class DynamicProblem { kNone, kLocked, kVulkan, kOldStreamline, kUnsupported, kRefused };

struct Now {
  bool started = false;  // the game has set its frame generation options
  unsigned setting = kGamesChoice;
  unsigned applied = kGamesChoice;  // the setting when the game last set its options
  Request asked, sent;              // by the game, and to Streamline
  int error = 0;                    // Streamline's last result
  bool refused = false;             // Streamline turned down the override
  DynamicProblem dynamic_problem = DynamicProblem::kNone;
  unsigned shown = 0;  // frames per rendered frame, measured or from Streamline. 0 if unknown
  bool vulkan = false;

  bool provider = false;  // nvngx_dlssg.dll is loaded
  unlock::Provider::State provider_state = unlock::Provider::State::kUnsupported;
  std::string provider_detail;
  bool unlocked_late = false;

  bool plugin = false;  // sl.dlss_g.dll is loaded
  bool plugin_patched = false;
  unsigned plugin_max = 0;  // most generated frames, 0 if unknown
  bool plugin_has_dynamic = false;
};

inline panel::Summary Unsupported(const std::string& gpu) {
  return {"This card isn't supported",
          "Ada MFG Lite only works on GeForce RTX 40 cards. Found: " + gpu + ". Nothing was changed.", Tone::kProblem};
}

inline std::string DynamicReason(const Now& now) {
  switch (now.dynamic_problem) {
    case DynamicProblem::kLocked:
      return "Frame Generation isn't unlocked yet. Turn frame generation off and on in the game.";
    case DynamicProblem::kVulkan:
      return "Dynamic only works in DirectX 12 games, and this one uses Vulkan. Pick a fixed multiplier instead.";
    case DynamicProblem::kOldStreamline:
      return std::string("This game's Streamline doesn't have Dynamic. Update it to ") + kStreamline + ".";
    case DynamicProblem::kRefused:
      return "Streamline refused Dynamic. Pick a fixed multiplier instead.";
    default:
      return "Streamline says Dynamic isn't supported here. Pick a fixed multiplier instead.";
  }
}

// Whether the fixed multiplier that's set is more than the game's Streamline can do.
inline bool Capped(const Now& now) {
  return now.setting > kDynamic && now.plugin_max != 0 && now.setting - 1 > now.plugin_max;
}

inline panel::Summary Summarize(const Now& now) {
  using State = unlock::Provider::State;
  if (now.provider && now.provider_state != State::kPatched) {
    std::string detail;
    switch (now.provider_state) {
      case State::kTooOld:
        detail = "Frame Generation is too old. In the NVIDIA App, set DLSS Override - Frame Generation to Latest, then restart "
                 "the game.";
        break;
      case State::kAlreadyPatched:
        detail = "Another mod already changed Frame Generation. Remove it, then restart the game.";
        break;
      default:
        detail = "This Frame Generation couldn't be unlocked: " + now.provider_detail + ".";
    }
    return {"Not unlocked", detail, Tone::kProblem};
  }
  if (!now.started) return {"Waiting for the game", "Turn on frame generation in the game's settings.", Tone::kPlain};
  if (now.asked.mode == sl::DLSSGMode::eOff) {
    return {"Frame generation is off", "Turn it on in the game's settings.", Tone::kPlain};
  }
  if (now.error != 0) {
    return {"Frame generation failed",
            "Streamline returned error " + std::to_string(now.error) + ". Try turning frame generation off and on in the game.",
            Tone::kProblem};
  }

  std::string running = "Running ";
  const bool dynamic = now.sent.mode == sl::DLSSGMode::eDynamic;
  if (now.shown >= 2) {
    running += "at " + std::to_string(now.shown) + "x" + (dynamic ? " (Dynamic)" : "");
  } else {
    running += dynamic ? "in Dynamic" : "at " + Multiple(now.sent.generated);
  }

  // Some games only set their options when frame generation is switched on.
  if (now.setting != now.applied) {
    const std::string wanted = now.setting == kGamesChoice ? "the game's choice"
                               : now.setting == kDynamic   ? "Dynamic"
                                                           : Multiple(now.setting - 1);
    return {running, "To change to " + wanted + ", turn frame generation off and on in the game.", Tone::kProblem};
  }
  if (now.setting == kDynamic && now.sent.mode != sl::DLSSGMode::eDynamic) {
    return {running + ", not Dynamic", DynamicReason(now), Tone::kProblem};
  }
  if (now.setting > kDynamic && now.sent != Request{now.sent.mode, now.setting - 1}) {
    const std::string wanted = Multiple(now.setting - 1);
    std::string detail = "Frame Generation isn't unlocked yet. Turn frame generation off and on in the game.";
    if (now.refused) {
      detail = "Streamline refused the override. Pick a lower multiplier.";
    } else if (Capped(now)) {
      detail = "This game's Streamline stops at " + Multiple(now.plugin_max) + ". For " + wanted + ", update it to " +
               kStreamline + ".";
    }
    return {running + ", not " + wanted, detail, Tone::kProblem};
  }

  // Games can leave it on in menus and loading screens without generating anything.
  if (now.shown == 1) {
    return {"Frame generation is paused", "It's set to " + Name(now.sent) + ", but no generated frames are being shown.",
            Tone::kPlain};
  }
  if (now.setting == kGamesChoice) return {running, "Using the game's own setting.", Tone::kGood};
  if (Name(now.sent) == Name(now.asked)) return {running, "Same as the game asked for.", Tone::kGood};
  return {running, "The game asked for " + Name(now.asked) + ".", Tone::kGood};
}

inline panel::Note ProviderNote(const Now& now) {
  using State = unlock::Provider::State;
  if (!now.provider) return {"Not loaded yet"};
  switch (now.provider_state) {
    case State::kPatched:
      if (now.unlocked_late) return {"Unlocked late, may stop at 2x", Tone::kProblem};
      return {"Unlocked", Tone::kGood};
    case State::kTooOld:         return {"Needs 310.7 or newer", Tone::kProblem};
    case State::kAlreadyPatched: return {"Changed by another mod", Tone::kProblem};
    default:                     return {"Not unlocked", Tone::kProblem};
  }
}

inline panel::Note PluginNote(const Now& now) {
  if (!now.plugin) return {"Not loaded yet"};
  if (!now.plugin_patched) return {};
  if (now.plugin_max == 0) return {"Its frame limit wasn't found", Tone::kProblem};
  const bool wants_dynamic = now.setting == kDynamic && !now.plugin_has_dynamic && !now.vulkan;
  std::string text = "Up to " + Multiple(now.plugin_max);
  if (wants_dynamic) {
    text += ", no Dynamic";
  } else if (now.plugin_has_dynamic && !now.vulkan) {
    text += " and Dynamic";
  }
  return {text, wants_dynamic || Capped(now) || now.plugin_max == 1 ? Tone::kProblem : Tone::kPlain};
}

inline panel::Note HudNote(hud::Bits image, hud::Bits screen) {
  if (image == hud::Bits::kUnknown || screen == hud::Bits::kUnknown) return {};
  if (image == screen) return {std::string(hud::Name(image)) + ", same as the final picture"};
  return {std::string(hud::Name(image)) + ", the final picture is " + hud::Name(screen)};
}

// Only says something when the setting needs a restart or couldn't be applied.
inline panel::Note PacingNote(bool wanted, bool started_with, const std::string& problem) {
  if (wanted != started_with) return {std::string("Restart the game to turn this ") + (wanted ? "on." : "off."), Tone::kProblem};
  if (wanted && !problem.empty()) return {"Couldn't be turned on: " + problem + ".", Tone::kProblem};
  return {};
}

}  // namespace status
