// The patches for NVIDIA's two frame generation DLLs. Nothing here touches the
// files on disk: NGX checks the DLL's signature when it loads, so an edited file
// makes frame generation disappear, but the loaded copy isn't checked again.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "patch.hpp"
#include "pe.hpp"
#include "timing_kernel.hpp"

namespace unlock {

// nvngx_dlssg.dll, which generates the frames.
struct Provider {
  enum class State { kPatched, kTooOld, kAlreadyPatched, kUnsupported };

  State state = State::kUnsupported;
  std::string detail;
  timing::Method method = timing::Method::kAuto;
  std::unique_ptr<std::vector<uint8_t>> fatbin;  // the DLL points into this once patched
  PatchSet patches;
};

bool IsProvider(const pe::Image& image);

// Applies the unlock and the timing fix together, or neither. The unlock on its
// own raises the frame count without making motion any smoother.
void PatchProvider(const pe::Image& image, timing::Method method, Provider& out);

// sl.dlss_g.dll, Streamline's plugin that drives it.
bool IsPlugin(const pe::Image& image);

// Stops the plugin from lowering its own frame limit to a stale value. Returns
// the most frames it can generate per rendered frame, or 0 if that's unknown.
unsigned PatchPluginLimit(const pe::Image& image, PatchSet& patches);

// Whether this version knows sl::DLSSGMode::eDynamic. Older ones treat it as an error.
bool HasDynamicMode(const pe::Image& image);

// Makes the plugin space frames out in software instead of asking the display
// hardware to. Only for games that freeze at 3x or higher.
bool PatchPluginPacing(const pe::Image& image, PatchSet& patches, std::string& why);

}  // namespace unlock
