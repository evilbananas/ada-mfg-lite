// Checks DLLs without starting a game: check.exe [--no-gpu] <nvngx_dlssg or sl.dlss_g DLL>...
//
// Each DLL is mapped without running any of its code, patched, compared with what
// it should look like, and restored. The replacement kernels are compiled by the
// installed NVIDIA driver, which needs an RTX 40 card. --no-gpu skips that part.
#include <windows.h>

#include <bcrypt.h>

#include <cstdio>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

#include "../src/gpu.hpp"
#include "../src/unlock.hpp"

namespace {

int g_failures = 0;

void Expect(bool ok, const char* what) {
  std::printf("    %s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++g_failures;
}

// The few functions needed from the CUDA driver API.
struct Cuda {
  int(__stdcall* init)(unsigned) = nullptr;
  int(__stdcall* device)(int*, int) = nullptr;
  int(__stdcall* context)(void**, unsigned, int) = nullptr;
  int(__stdcall* load)(void**, const void*) = nullptr;
  int(__stdcall* unload)(void*) = nullptr;
  int(__stdcall* function)(void**, void*, const char*) = nullptr;
  int(__stdcall* attribute)(int*, int, void*) = nullptr;
  bool ready = false;

  Cuda() {
    SetEnvironmentVariableW(L"CUDA_CACHE_DISABLE", L"1");  // always compile, never reuse
    const HMODULE dll = LoadLibraryExW(L"nvcuda.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (dll == nullptr) return;
    const auto get = [&](auto& to, const char* name) {
      to = reinterpret_cast<std::remove_reference_t<decltype(to)>>(reinterpret_cast<void*>(GetProcAddress(dll, name)));
      return to != nullptr;
    };
    int id = 0;
    void* current = nullptr;
    ready = get(init, "cuInit") && get(device, "cuDeviceGet") && get(context, "cuCtxCreate_v2") &&
            get(load, "cuModuleLoadData") && get(unload, "cuModuleUnload") && get(function, "cuModuleGetFunction") &&
            get(attribute, "cuFuncGetAttribute") && init(0) == 0 && device(&id, 0) == 0 && context(&current, 0, id) == 0;
  }

  bool Compile(const std::vector<uint8_t>& fatbin, const std::string& name) {
    void* module = nullptr;
    void* kernel = nullptr;
    const int loaded = load(&module, fatbin.data());
    if (loaded != 0) {
      std::printf("          the driver returned error %d\n", loaded);
      return false;
    }
    const bool ok = function(&kernel, module, name.c_str()) == 0;
    int shared = 0, registers = 0;
    if (ok) {
      attribute(&shared, 1, kernel);
      attribute(&registers, 4, kernel);
      std::printf("          %d registers, %d bytes of shared memory\n", registers, shared);
    }
    unload(module);
    return ok && shared == 7776;  // the two 3888-byte motion fields
  }
};

std::string Sha256(const std::vector<uint8_t>& bytes) {
  uint8_t hash[32] = {};
  BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<uint8_t*>(bytes.data()), static_cast<ULONG>(bytes.size()), hash,
             sizeof(hash));
  std::string text;
  char pair[3];
  for (const uint8_t byte : hash) {
    std::snprintf(pair, sizeof(pair), "%02X", byte);
    text += pair;
  }
  return text;
}

std::vector<uint8_t> Snapshot(const pe::Image& image) {
  std::vector<uint8_t> bytes;
  for (const bool code : {false, true}) {
    image.ForEachSection(code, [&](uint8_t* start, size_t length) { bytes.insert(bytes.end(), start, start + length); });
  }
  return bytes;
}

size_t Differences(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  size_t count = 0;
  for (size_t i = 0; i < a.size(); ++i) count += a[i] != b[i];
  return count;
}

// `cuda` is null with --no-gpu.
void CheckProvider(const pe::Image& image, Cuda* cuda) {
  const auto before = Snapshot(image);
  unlock::Provider result;
  unlock::PatchProvider(image, timing::Method::kAuto, result);
  std::printf("    %s\n", result.detail.c_str());
  if (result.state != unlock::Provider::State::kPatched) {
    // Being too old is expected. Anything else means NVIDIA changed what the patches look for.
    Expect(result.state == unlock::Provider::State::kTooOld, "can be patched, or is known to be too old");
    Expect(Differences(before, Snapshot(image)) == 0, "left unchanged");
    return;
  }
  unlock::Provider again;
  unlock::PatchProvider(image, timing::Method::kAuto, again);
  Expect(again.state == unlock::Provider::State::kAlreadyPatched, "a second patch is refused");
  result.patches.Revert();
  Expect(Differences(before, Snapshot(image)) == 0, "restores exactly");

  timing::Kernel kernel;
  std::string why;
  Expect(timing::Find(image, kernel, why), "finds the timing kernel");
  std::printf("          %s, %zu pointers, %s\n", kernel.name.c_str(), kernel.pointers.size(), kernel.known ? "known" : "changed");
  if (cuda != nullptr && !cuda->ready) {
    Expect(false, "CUDA is available");
    return;
  }
  for (const auto method : {timing::Method::kEdit, timing::Method::kRtx50}) {
    std::vector<uint8_t> fatbin;
    timing::Method used;
    const std::string name = method == timing::Method::kEdit ? "edited RTX 40 kernel" : "RTX 50 kernel for RTX 40";
    const bool built = timing::Build(kernel, method, fatbin, used, why);
    if (cuda == nullptr) {
      Expect(built, ("builds the " + name + " (not compiled)").c_str());
    } else {
      Expect(built && cuda->Compile(fatbin, kernel.name), ("compiles the " + name).c_str());
    }
    // RTX40MFG-Unlock published the hash of its output for the DLLs before 310.9.
    if (method == timing::Method::kEdit && kernel.name == "main_kernel") {
      Expect(Sha256(fatbin) == "19FB3CD5500BFD1FC88F96C36B381E096D6AB1DFC7B1DB02A04D40A00849104B",
             "is byte for byte the same as RTX40MFG-Unlock's");
    }
  }

  // Proves that the driver compiles our text and nothing else in the fatbin.
  if (cuda != nullptr) {
    timing::Kernel broken = kernel;
    broken.rtx50.replace(broken.rtx50.find("sub.ftz.f32 %f4"), 3, "xxx");
    std::vector<uint8_t> bad;
    timing::Method bad_method;
    Expect(timing::Build(broken, timing::Method::kRtx50, bad, bad_method, why) && !cuda->Compile(bad, kernel.name),
           "a broken kernel doesn't compile");
  }

  // A changed RTX 40 kernel must not be edited blindly.
  kernel.known = false;
  std::vector<uint8_t> fatbin;
  timing::Method used;
  Expect(!timing::Build(kernel, timing::Method::kEdit, fatbin, used, why), "won't edit a kernel it doesn't know");
  Expect(timing::Build(kernel, timing::Method::kAuto, fatbin, used, why) && used == timing::Method::kRtx50,
         "falls back to the RTX 50 kernel");
}

void CheckPlugin(const pe::Image& image) {
  const auto before = Snapshot(image);
  PatchSet limit, pacing;
  const unsigned maximum = unlock::PatchPluginLimit(image, limit);
  std::printf("    frame limit: %s\n", maximum == 0 ? "not found" : (std::to_string(maximum + 1) + "x").c_str());
  Expect(Differences(before, Snapshot(image)) == (maximum == 0 ? 0u : 1u), "changes one byte for the limit, or none");
  limit.Revert();
  const bool dynamic = unlock::HasDynamicMode(image);
  std::printf("    Dynamic mode: %s\n", dynamic ? "yes" : "no");
  std::string why;
  const bool paced = unlock::PatchPluginPacing(image, pacing, why);
  std::printf("    software pacing: %s\n", paced ? (std::to_string(pacing.Size()) + " places").c_str() : why.c_str());
  pacing.Revert();
  Expect(Differences(before, Snapshot(image)) == 0, "restores exactly");
  // Older versions can be missing some of these.
  if (!image.FileVersion().Before(2, 11, 1)) {
    Expect(maximum != 0 && dynamic && paced, "has the frame limit, Dynamic mode and software pacing");
  }
}

}  // namespace

int wmain(int count, wchar_t** arguments) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const bool no_gpu = count > 1 && std::wstring_view(arguments[1]) == L"--no-gpu";
  std::optional<Cuda> cuda;
  if (!no_gpu) {
    cuda.emplace();
    // Both should find an RTX 40 card. Only Windows can miss one, on some laptops.
    const gpu::Found windows = gpu::FromWindows(), driver = gpu::FromDriver();
    std::printf("  Windows lists %ls\n  the driver lists %ls\n", windows.name.c_str(), driver.name.c_str());
    Expect(driver.rtx40 && (windows.rtx40 || windows.name.empty()), "finds the RTX 40 card");
  }
  for (int i = no_gpu ? 2 : 1; i < count; ++i) {
    const auto path = std::filesystem::absolute(arguments[i]);
    std::printf("\n%ls\n", path.c_str());
    const HMODULE module = LoadLibraryExW(path.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    const auto image = pe::Open(module);
    if (!image) {
      Expect(false, "loads");
      continue;
    }
    const bool provider = unlock::IsProvider(*image);
    const bool plugin = unlock::IsPlugin(*image);
    std::printf("  %s %s\n", provider ? "DLSS Frame Generation" : plugin ? "Streamline plugin" : "neither DLL", image->FileVersion().Text().c_str());
    if (!provider && !plugin) Expect(false, "is one of NVIDIA's frame generation DLLs");
    if (provider) CheckProvider(*image, cuda ? &*cuda : nullptr);
    if (plugin) CheckPlugin(*image);
  }
  std::printf("\n%d failure(s)\n", g_failures);
  return g_failures == 0 ? 0 : 1;
}
