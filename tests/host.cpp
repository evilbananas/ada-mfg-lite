// Loads the addon the way ReShade does, then DLLs the way a game does, and checks
// that the addon patches them before their own code runs:
// host.exe <ada-mfg-lite.addon64> <nvngx_dlssg DLL> <sl.interposer.dll>
// Run it with OnScreenStats set to 0 and 1 in the environment.
#include <windows.h>

#include <cstdio>

#include "fake_reshade.hpp"

int wmain(int count, wchar_t** arguments) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (count < 4) return 2;
  using Init = bool (*)(HMODULE, HMODULE);
  using Uninit = void (*)(HMODULE, HMODULE);
  const HMODULE self = GetModuleHandleW(nullptr);

  char setting[8] = {};
  size_t size = sizeof(setting);
  const bool stats = ReShadeGetConfigValue(nullptr, nullptr, "", "OnScreenStats", setting, &size) && setting[0] == '1';
  const int events = stats ? 5 : 4;

  // Twice, because ReShade reloads its addons when a game makes a temporary device.
  for (int round = 0; round < 2; ++round) {
    const HMODULE addon = LoadLibraryW(arguments[1]);
    if (addon == nullptr) return std::printf("can't load the addon: %lu\n", GetLastError()), 1;
    const auto init = reinterpret_cast<Init>(reinterpret_cast<void*>(GetProcAddress(addon, "AddonInit")));
    const auto uninit = reinterpret_cast<Uninit>(reinterpret_cast<void*>(GetProcAddress(addon, "AddonUninit")));
    if (!init(addon, self) || g_registered != 1 || g_overlays != 1 || g_events != events) return std::printf("round %d didn't register\n", round), 1;
    if (round == 0) {
      uninit(addon, self);
      FreeLibrary(addon);
      if (g_registered != 0 || g_overlays != 0 || g_events != 0) return std::printf("didn't unregister\n"), 1;
    }
  }

  // All together first, as in a game, then the first one again after unloading.
  HMODULE dlls[16] = {};
  for (int i = 2; i < count && i < 16; ++i) {
    dlls[i] = LoadLibraryW(arguments[i]);
    std::printf("%ls: %s\n", arguments[i], dlls[i] != nullptr ? "loaded" : "failed to load");
    if (dlls[i] == nullptr) return 1;
  }
  for (const HMODULE dll : dlls) {
    if (dll != nullptr) FreeLibrary(dll);
  }
  std::printf("loading the first one again\n");
  return LoadLibraryW(arguments[2]) != nullptr ? 0 : 1;
}
