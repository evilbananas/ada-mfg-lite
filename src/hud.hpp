// Decides whether frame generation should use the HUD images a game sends.
//
// NVIDIA requires the HUD-less image to have the same color space as the final
// picture. An HDR mod can change the final picture without changing that image,
// and then moving objects get outlines. Streamline's tags don't say which color
// space an image uses, so this looks for an image with fewer bits than the picture.
// The other way round is normal: Cyberpunk 2077's own HDR sends a 16-bit float image
// for a 10-bit picture.
#pragma once

#include <cstdint>
#include <vector>

namespace hud {

enum class Mode { kAuto, kUse, kIgnore };

enum class Bits { kUnknown, k8, k10, k11Float, k16Float };  // in order, fewest first

inline const char* Name(Bits bits) {
  switch (bits) {
    case Bits::k8:       return "8-bit";
    case Bits::k10:      return "10-bit";
    case Bits::k11Float: return "11-bit float";
    case Bits::k16Float: return "16-bit float";
    default:             return "unknown";
  }
}

// ReShade uses the DXGI numbers for these formats on every API.
inline Bits FromDxgi(uint32_t format) {
  switch (format) {
    case 9: case 10:                              return Bits::k16Float;  // R16G16B16A16
    case 23: case 24: case 89:                    return Bits::k10;       // R10G10B10A2
    case 26:                                      return Bits::k11Float;  // R11G11B10
    case 27: case 28: case 29:                                            // R8G8B8A8
    case 87: case 88: case 90: case 91: case 92: case 93: return Bits::k8;  // B8G8R8A8, B8G8R8X8
    default:                                      return Bits::kUnknown;
  }
}

inline Bits FromVulkan(uint32_t format) {
  switch (format) {
    case 37: case 43: case 44: case 50: case 51: case 57: return Bits::k8;  // R8G8B8A8, B8G8R8A8, A8B8G8R8
    case 58: case 64:                                     return Bits::k10;       // A2R10G10B10, A2B10G10R10
    case 97:                                              return Bits::k16Float;  // R16G16B16A16
    case 122:                                             return Bits::k11Float;  // B10G11R11
    default:                                              return Bits::kUnknown;
  }
}

struct Picture {
  uint32_t width = 0, height = 0;
  Bits bits = Bits::kUnknown;
};

// The swap chains that exist now. Some games also make small temporary ones.
class Screens {
 public:
  void Set(const void* id, const Picture& picture) {
    Remove(id);
    screens_.push_back({id, picture});
  }
  void Remove(const void* id) {
    std::erase_if(screens_, [&](const Screen& screen) { return screen.id == id; });
  }
  // The newest one with the image's size, or the only one if there is just one.
  Bits For(const Picture& image) const {
    for (auto screen = screens_.rbegin(); screen != screens_.rend(); ++screen) {
      if (screen->picture.width == image.width && screen->picture.height == image.height) return screen->picture.bits;
    }
    return screens_.size() == 1 ? screens_.front().picture.bits : Bits::kUnknown;
  }

 private:
  struct Screen {
    const void* id;
    Picture picture;
  };
  std::vector<Screen> screens_;
};

// Only true when both are known, so anything unfamiliar is left as the game sent it.
inline bool Mismatch(Bits image, Bits screen) {
  return image != Bits::kUnknown && screen != Bits::kUnknown && image < screen;
}

inline bool ShouldIgnore(Mode mode, bool mismatch) { return mode == Mode::kIgnore || (mode == Mode::kAuto && mismatch); }

}  // namespace hud
