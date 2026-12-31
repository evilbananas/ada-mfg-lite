// Works out the real fps, the final fps and the multiplier from two running totals.
// It only looks at the numbers it's given, so tests/status.cpp can check it.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace stats {

constexpr unsigned kMaxMultiplier = 6;

// Tells which frames are new. Games can ask Streamline for the same frame several
// times, and Cyberpunk 2077 does it from several threads, so a different number than
// last time isn't enough. Only a higher one counts. Found by Matias Lombo.
class FrameIds {
 public:
  bool IsNew(uint32_t id) {
    if (seen_ && id + uint64_t{1000} < highest_) seen_ = false;  // the numbers started again
    if (seen_ && id <= highest_) return false;
    seen_ = true;
    highest_ = id;
    return true;
  }

 private:
  bool seen_ = false;
  uint32_t highest_ = 0;
};

struct Rates {
  double real = 0, final = 0;  // fps, 0 if unknown
  unsigned multiplier = 0;     // 1 while no generated frames are shown, 0 if unknown
};

// Averages over a second, which keeps the multiplier right when a count is off by a
// frame, and has new numbers every half second.
class Meter {
 public:
  // Takes the time in seconds and the totals so far, which may wrap around. Returns
  // whether there are new rates.
  bool Add(double now, uint32_t final, uint32_t real) {
    const Sample& last = samples_[2];
    if (count_ > 0 && (now < last.time || now - last.time > 2.0 || final - last.final > 0x7FFFFFFFu)) *this = {};
    if (count_ > 0 && now - last.time < 0.5) return false;
    samples_ = {samples_[1], samples_[2], {now, final, real}};
    if (count_ < 3) ++count_;
    if (count_ < 3) return false;
    const Sample& first = samples_[0];
    const uint32_t finals = final - first.final, reals = real - first.real;
    const double seconds = now - first.time;
    rates_ = {reals / seconds, finals / seconds, 0};
    if (reals != 0 && finals != 0) {
      const long ratio = std::lround(static_cast<double>(finals) / reals);
      // More than Streamline can do means the real frames weren't all counted.
      if (ratio <= static_cast<long>(kMaxMultiplier)) rates_.multiplier = ratio < 1 ? 1u : static_cast<unsigned>(ratio);
    }
    return true;
  }
  const Rates& Now() const { return rates_; }

 private:
  struct Sample {
    double time = 0;
    uint32_t final = 0, real = 0;
  };
  std::array<Sample, 3> samples_{};  // oldest first
  int count_ = 0;
  Rates rates_;
};

// For when the final frames can't be counted.
inline Rates FromMultiplier(const Rates& measured, unsigned multiplier) {
  if (measured.real == 0) return measured;
  return {measured.real, measured.real * multiplier, multiplier};
}

// What the on-screen stats say, or nothing while there's nothing to show.
inline std::string Line(const Rates& rates, bool generating, bool dynamic) {
  if (rates.final == 0) return {};
  const std::string final = std::to_string(std::lround(rates.final)) + " fps";
  if (!generating || rates.multiplier == 0) return final;
  return std::to_string(rates.multiplier) + (dynamic ? "x (D) | " : "x | ") + std::to_string(std::lround(rates.real)) + " / " + final;
}

}  // namespace stats
