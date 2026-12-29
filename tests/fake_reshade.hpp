// Stands in for ReShade in the tests. Settings come from environment variables.
#pragma once
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define API extern "C" __declspec(dllexport)

namespace {
int g_registered = 0, g_overlays = 0, g_events = 0;
}

// Stand-ins for the ReShade functions the addon looks up by name.
API bool ReShadeRegisterAddon(void*, uint32_t) { return ++g_registered > 0; }
API void ReShadeUnregisterAddon(void*) { --g_registered; }
API void ReShadeLogMessage(void*, int level, const char* text) { std::printf("  [%d] %s\n", level, text); }
API void ReShadeRegisterOverlay(const char*, void*) { ++g_overlays; }
API void ReShadeUnregisterOverlay(const char*, void*) { --g_overlays; }
API void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
API bool ReShadeGetConfigValue(void*, void*, const char*, const char* key, char* value, size_t* size) {
  char* text = nullptr;
  size_t length = 0;
  if (_dupenv_s(&text, &length, key) != 0 || text == nullptr) return false;
  strcpy_s(value, *size, text);
  *size = std::strlen(text);
  std::free(text);
  return true;
}
API void ReShadeRegisterEvent(uint32_t, void*) { ++g_events; }
API void ReShadeUnregisterEvent(uint32_t, void*) { --g_events; }
API const void* ReShadeGetImGuiFunctionTable(uint32_t) {
  static const void* table[1024] = {};
  return table;
}
