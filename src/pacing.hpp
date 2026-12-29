// Decides whether to force Streamline's software pacing on. Most games are fine
// without it, so the automatic setting only uses it for games known to need it.
#pragma once

#include <cwchar>
#include <string>

#include "pe.hpp"

namespace pacing {

enum class Mode { kAuto, kOn, kOff };

struct Game {
  const wchar_t* exe;
  pe::Version fine_since;  // the oldest Streamline version seen working without it
};

// Only add a game after seeing it stutter without software pacing and run
// smoothly with it.
inline const Game kGames[] = {
    // Stutters above 2x with the Streamline 2.11.1 it ships. Versions between that
    // and 2.14.16 haven't been tried.
    {L"DOOMTheDarkAges.exe", {2, 14, 16}},
};

inline bool Wanted(Mode mode, const std::wstring& exe, const pe::Version& streamline) {
  if (mode != Mode::kAuto) return mode == Mode::kOn;
  for (const Game& game : kGames) {
    if (_wcsicmp(exe.c_str(), game.exe) == 0) {
      return streamline.Known() && streamline.Before(game.fine_since);
    }
  }
  return false;
}

}  // namespace pacing
