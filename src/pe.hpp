// Read-only view of a DLL that Windows has already mapped into this process.
#pragma once

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

namespace pe {

struct Version {
  uint16_t major = 0, minor = 0, build = 0, revision = 0;

  bool Known() const { return major != 0; }
  bool Before(uint16_t other_major, uint16_t other_minor, uint16_t other_build = 0) const {
    if (major != other_major) return major < other_major;
    if (minor != other_minor) return minor < other_minor;
    return build < other_build;
  }
  bool Before(const Version& other) const { return Before(other.major, other.minor, other.build); }
  std::string Text() const {
    if (!Known()) return "unknown version";
    return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(build);
  }
};

struct Image {
  uint8_t* base = nullptr;
  size_t size = 0;
  const IMAGE_NT_HEADERS64* nt = nullptr;

  bool Contains(uint64_t address, size_t length = 1) const {
    const auto start = reinterpret_cast<uint64_t>(base);
    return address >= start && length <= size && address - start <= size - length;
  }

  // Calls fn(start, length) for every section, filtered by whether it holds code.
  template <typename Fn>
  void ForEachSection(bool code, Fn&& fn) const {
    const auto* section = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
      if ((section->Characteristics & IMAGE_SCN_MEM_READ) == 0) continue;
      if (((section->Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0) != code) continue;
      if (section->VirtualAddress >= size) continue;
      const size_t room = size - section->VirtualAddress;
      const size_t length = section->Misc.VirtualSize < room ? section->Misc.VirtualSize : room;
      fn(base + section->VirtualAddress, length);
    }
  }

  void* Export(std::string_view name) const {
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (dir.VirtualAddress == 0 || dir.VirtualAddress + sizeof(IMAGE_EXPORT_DIRECTORY) > size) return nullptr;
    const auto* exports = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + dir.VirtualAddress);
    const auto* names = reinterpret_cast<const uint32_t*>(base + exports->AddressOfNames);
    const auto* ordinals = reinterpret_cast<const uint16_t*>(base + exports->AddressOfNameOrdinals);
    const auto* functions = reinterpret_cast<const uint32_t*>(base + exports->AddressOfFunctions);
    for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
      if (name == reinterpret_cast<const char*>(base + names[i])) return base + functions[ordinals[i]];
    }
    return nullptr;
  }

  // Reads the version resource in memory. The Win32 version functions load
  // version.dll, which isn't safe while Windows is in the middle of loading a DLL.
  Version FileVersion() const {
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE];
    if (dir.VirtualAddress == 0 || dir.VirtualAddress + static_cast<size_t>(dir.Size) > size) return {};
    for (size_t at = 0; at + sizeof(VS_FIXEDFILEINFO) <= dir.Size; at += 4) {
      VS_FIXEDFILEINFO info;
      std::memcpy(&info, base + dir.VirtualAddress + at, sizeof(info));
      if (info.dwSignature != VS_FFI_SIGNATURE || info.dwStrucVersion != VS_FFI_STRUCVERSION) continue;
      return {HIWORD(info.dwFileVersionMS), LOWORD(info.dwFileVersionMS), HIWORD(info.dwFileVersionLS),
              LOWORD(info.dwFileVersionLS)};
    }
    return {};
  }
};

inline std::optional<Image> Open(void* module) {
  if (module == nullptr) return std::nullopt;
  Image image;
  image.base = static_cast<uint8_t*>(module);
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.base);
  if (dos->e_magic != IMAGE_DOS_SIGNATURE) return std::nullopt;
  image.nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image.base + dos->e_lfanew);
  if (image.nt->Signature != IMAGE_NT_SIGNATURE) return std::nullopt;
  if (image.nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return std::nullopt;
  image.size = image.nt->OptionalHeader.SizeOfImage;
  return image;
}

}  // namespace pe
