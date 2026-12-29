// Finds out whether this PC has an RTX 40 card.
#pragma once

#include <windows.h>

#include <array>
#include <cstdint>
#include <cwchar>
#include <string>

namespace gpu {

struct Found {
  std::wstring name;  // the RTX 40 card, or the first NVIDIA one, or empty
  bool rtx40 = false;
};

// Asks Windows, which needs no NVIDIA code. Some laptops don't list the NVIDIA GPU
// here, so finding none proves nothing.
inline Found FromWindows() {
  Found found;
  DISPLAY_DEVICEW device = {sizeof(device)};
  for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i, device.cb = sizeof(device)) {
    const std::wstring id = device.DeviceID;
    const size_t at = id.find(L"VEN_10DE&DEV_");
    if (at == std::wstring::npos) continue;
    // PCI device ids of the RTX 40 family (AD102 to AD107) are 0x2600 to 0x28FF.
    const unsigned long number = std::wcstoul(id.substr(at + 13, 4).c_str(), nullptr, 16);
    const bool match = number >= 0x2600 && number <= 0x28FF;
    if (found.name.empty() || (match && !found.rtx40)) found.name = device.DeviceString;
    found.rtx40 = found.rtx40 || match;
  }
  return found;
}

// Asks NVIDIA's driver, which also lists a laptop's second GPU. DLSS-G compares the
// same architecture id. The function numbers are from NVIDIA's public nvapi headers.
inline Found FromDriver() {
  constexpr uint32_t kInitialize = 0x0150E828, kEnumPhysicalGpus = 0xE5AC921F, kGetArchInfo = 0xD8265D24,
                     kGetFullName = 0xCEEE8E9F, kRtx40 = 0x190;
  struct ArchInfo {
    uint32_t version = sizeof(ArchInfo) | 2 << 16;
    uint32_t architecture = 0, implementation = 0, revision = 0;
  };

  Found found;
  // Stays loaded. The game uses it too.
  const HMODULE dll = LoadLibraryExW(L"nvapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (dll == nullptr) return found;
  const auto query = reinterpret_cast<void*(__cdecl*)(uint32_t)>(
      reinterpret_cast<void*>(GetProcAddress(dll, "nvapi_QueryInterface")));
  if (query == nullptr) return found;
  const auto initialize = reinterpret_cast<int(__cdecl*)()>(query(kInitialize));
  const auto enumerate = reinterpret_cast<int(__cdecl*)(void**, uint32_t*)>(query(kEnumPhysicalGpus));
  const auto get_arch = reinterpret_cast<int(__cdecl*)(void*, ArchInfo*)>(query(kGetArchInfo));
  const auto get_name = reinterpret_cast<int(__cdecl*)(void*, char*)>(query(kGetFullName));
  std::array<void*, 64> gpus{};
  uint32_t count = 0;
  if (initialize == nullptr || enumerate == nullptr || get_arch == nullptr || get_name == nullptr) return found;
  if (initialize() != 0 || enumerate(gpus.data(), &count) != 0) return found;
  for (uint32_t i = 0; i < count && i < gpus.size(); ++i) {
    ArchInfo info;
    const bool match = get_arch(gpus[i], &info) == 0 && info.architecture == kRtx40;
    std::array<char, 64> name{};
    if (get_name(gpus[i], name.data()) != 0) name = {"unknown NVIDIA GPU"};
    if (found.name.empty() || (match && !found.rtx40)) {
      found.name.assign(name.data(), name.data() + std::char_traits<char>::length(name.data()));
    }
    found.rtx40 = found.rtx40 || match;
  }
  return found;
}

inline Found Find() {
  const Found found = FromWindows();
  return found.name.empty() ? FromDriver() : found;
}

}  // namespace gpu
