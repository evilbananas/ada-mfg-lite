#include "unlock.hpp"

#include <cstdio>

namespace unlock {
namespace {

// NVAPI architecture ids. DLSS-G compares the GPU's id to the RTX 50 one.
constexpr uint8_t kRtx50Low = 0xB0;  // 0x1B0
constexpr uint8_t kRtx40Low = 0x90;  // 0x190

struct Gates {
  uint8_t* limit = nullptr;     // cmp r32, id / jl / mov edi, 5: the advertised maximum
  uint8_t* generate = nullptr;  // cmp eax, id / setae al: whether to generate more than one
  size_t limits = 0, generates = 0;
};

Gates FindGates(const pe::Image& image, uint8_t id) {
  Gates gates;
  image.ForEachSection(true, [&](uint8_t* start, size_t length) {
    for (size_t at = 0; at + 17 <= length; ++at) {
      const uint8_t* p = start + at;
      if (p[0] == 0x81 && p[1] >= 0xF8 && p[2] == id && p[3] == 1 && p[4] == 0 && p[5] == 0 &&  //
          p[6] == 0x0F && p[7] == 0x8C && p[12] == 0xBF && p[13] == 5 && p[14] == 0) {
        gates.limit = start + at + 2;
        ++gates.limits;
      }
      if (p[0] == 0x3D && p[1] == id && p[2] == 1 && p[3] == 0 && p[4] == 0 &&  //
          p[5] == 0x0F && p[6] == 0x93 && p[7] == 0xC0) {
        gates.generate = start + at + 1;
        ++gates.generates;
      }
    }
  });
  return gates;
}

uint8_t* FindText(const pe::Image& image, std::string_view text) {
  uint8_t* found = nullptr;
  image.ForEachSection(false, [&](uint8_t* start, size_t length) {
    if (found != nullptr || length < text.size()) return;
    const size_t at = std::string_view(reinterpret_cast<char*>(start), length).find(text);
    if (at != std::string_view::npos) found = start + at;
  });
  return found;
}

int32_t Disp32(const uint8_t* at) {
  int32_t value;
  std::memcpy(&value, at, sizeof(value));
  return value;
}

// mov byte ptr [reg+disp32], imm8
bool IsByteStore(const uint8_t* p) { return p[0] == 0xC6 && p[1] >= 0x80 && p[1] <= 0x87 && p[1] != 0x84; }

}  // namespace

bool IsProvider(const pe::Image& image) {
  return image.Export("NVSDK_NGX_D3D12_CreateFeature") != nullptr &&
         FindText(image, "DLSSG.BackbufferSubrectBaseX") != nullptr;
}

void PatchProvider(const pe::Image& image, timing::Method method, Provider& out) {
  const Gates gates = FindGates(image, kRtx50Low);
  if (gates.limits != 1 || gates.generates != 1) {
    const Gates others = FindGates(image, kRtx40Low);
    if (others.limits == 1 && others.generates == 1) {
      out.state = Provider::State::kAlreadyPatched;
      out.detail = "another mod already unlocked it";
    } else if (const auto version = image.FileVersion(); version.Known() && version.Before(310, 7)) {
      out.state = Provider::State::kTooOld;
      out.detail =
          "older than 310.7, which isn't supported; if the game uses this one, set the NVIDIA App's frame generation "
          "override to Latest";
    } else {
      out.detail = "its RTX 50 checks weren't found";
    }
    return;
  }

  timing::Kernel kernel;
  if (!timing::Find(image, kernel, out.detail)) return;
  auto fatbin = std::make_unique<std::vector<uint8_t>>();
  if (!timing::Build(kernel, method, *fatbin, out.method, out.detail)) return;

  const auto address = reinterpret_cast<uint64_t>(fatbin->data());
  for (uint8_t* pointer : kernel.pointers) out.patches.Add(pointer, &address, sizeof(address));
  out.patches.Add(gates.limit, &kRtx40Low, 1);
  out.patches.Add(gates.generate, &kRtx40Low, 1);
  if (!out.patches.Commit()) {
    out.detail = "Windows refused to make its memory writable";
    return;
  }
  out.fatbin = std::move(fatbin);
  out.state = Provider::State::kPatched;
  out.detail = out.method == timing::Method::kEdit ? "timing fix: edited RTX 40 kernel" : "timing fix: RTX 50 kernel";
}

bool IsPlugin(const pe::Image& image) {
  return image.Export("slGetPluginFunction") != nullptr && FindText(image, "slDLSSGSetOptions") != nullptr;
}

// Found by mavismmg in STALKER 2. The plugin computes min(limit, its own maximum)
// as mov edx, maximum / cmp ecx, edx / cmovb edx, ecx, where ecx is a limit it may
// have read before the unlock was in place. Turning the last instruction into
// cmovb edx, edx leaves the plugin's own maximum.
unsigned PatchPluginLimit(const pe::Image& image, PatchSet& patches) {
  uint8_t* found = nullptr;
  size_t hits = 0;
  image.ForEachSection(true, [&](uint8_t* start, size_t length) {
    constexpr uint8_t kTail[] = {0, 0, 0, 0x3B, 0xCA, 0x0F, 0x42, 0xD1};
    for (size_t at = 0; at + 10 <= length; ++at) {
      const uint8_t* p = start + at;
      if (p[0] != 0xBA || p[1] < 1 || p[1] > 8 || std::memcmp(p + 2, kTail, sizeof(kTail)) != 0) continue;
      found = start + at;
      ++hits;
    }
  });
  if (hits != 1) return 0;
  const unsigned maximum = found[1];
  constexpr uint8_t kEdxEdx = 0xD2;
  patches.Add(found + 9, &kEdxEdx, 1);
  return patches.Commit() ? maximum : 0;
}

bool HasDynamicMode(const pe::Image& image) { return FindText(image, "checkDynamicMFGSupport") != nullptr; }

// The method is Dreamt's. The plugin already has a software path for old DLLs: it
// logs a message and sets a flag. Which flag, and whether 0 or 1 turns the hardware
// path off, differs between versions, so read both from the code after the message
// and then make every other write to that flag store the same value.
bool PatchPluginPacing(const pe::Image& image, PatchSet& patches, std::string& why) {
  const uint8_t* message = FindText(image, "FG1 DLL has been detected");
  if (message == nullptr) {
    why = "this Streamline version has no software pacing";
    return false;
  }

  int32_t field = 0;
  int value = -1;
  image.ForEachSection(true, [&](uint8_t* start, size_t length) {
    for (size_t at = 0; at + 7 <= length && value < 0; ++at) {
      const uint8_t* p = start + at;
      if ((p[0] != 0x48 && p[0] != 0x4C) || p[1] != 0x8D || (p[2] & 0xC7) != 0x05) continue;
      if (p + 7 + Disp32(p + 3) != message) continue;
      for (size_t next = at + 7; next + 7 <= length && next < at + 0x200; ++next) {
        const uint8_t* q = start + next;
        if (!IsByteStore(q) || q[6] > 1 || Disp32(q + 2) <= 0x100 || Disp32(q + 2) >= 0x20000) continue;
        field = Disp32(q + 2);
        value = q[6];
        break;
      }
    }
  });
  if (value < 0) {
    why = "the pacing flag wasn't found";
    return false;
  }

  const auto wanted = static_cast<uint8_t>(value);
  image.ForEachSection(true, [&](uint8_t* start, size_t length) {
    for (size_t at = 0; at + 7 <= length; ++at) {
      uint8_t* p = start + at;
      if (IsByteStore(p) && Disp32(p + 2) == field && p[6] == 1 - wanted) {
        patches.Add(p + 6, &wanted, 1);
      }
      // mov byte ptr [reg+disp32], sil and similar, used since Streamline 2.13. It's
      // as long as the constant form, so one can replace the other.
      if (p[0] == 0x40 && p[1] == 0x88 && (p[2] & 0xC0) == 0x80 && (p[2] & 7) != 4 && Disp32(p + 3) == field) {
        uint8_t store[7] = {0xC6, static_cast<uint8_t>(0x80 | (p[2] & 7)), 0, 0, 0, 0, wanted};
        std::memcpy(store + 2, &field, sizeof(field));
        patches.Add(p, store, sizeof(store));
      }
    }
  });
  if (patches.Size() == 0) {
    why = "nothing sets the pacing flag in a form this can change";
    return false;
  }
  if (!patches.Commit()) {
    why = "Windows refused to make its memory writable";
    return false;
  }
  return true;
}

}  // namespace unlock
