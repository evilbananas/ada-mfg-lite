#include "timing_kernel.hpp"

#include <algorithm>
#include <map>
#include <string_view>

namespace timing {
namespace {

constexpr uint32_t kFatbinMagic = 0xBA55ED50;
constexpr size_t kFatbinHeader = 16;
constexpr uint16_t kKindPtx = 1;
constexpr uint32_t kRtx40Arch = 89;
constexpr uint32_t kRtx50Arch = 120;
constexpr uint64_t kFlagsUncompressed = 0x41;

// Length and hash of the RTX 40 PTX with the kernel's own name taken out. NVIDIA
// renamed every kernel in 310.9, but this program is otherwise the same in every
// DLL checked from 310.4 to 310.9.16.
constexpr size_t kKnownLength = 99230;
constexpr uint64_t kKnownHash = 0x7daef00ef311ba0c;

constexpr std::string_view kHalf = "0f3F000000;";
constexpr size_t kHalfMultiplies = 104;

template <typename T>
T Read(const uint8_t* at) {
  T value;
  std::memcpy(&value, at, sizeof(value));
  return value;
}

template <typename T>
void Store(std::vector<uint8_t>& to, size_t at, T value) {
  std::memcpy(to.data() + at, &value, sizeof(value));
}

struct Entry {
  size_t offset = 0;
  uint16_t kind = 0;
  uint32_t arch = 0, header = 0, compressed = 0;
  uint64_t payload = 0, raw = 0;
};

std::vector<Entry> Entries(const uint8_t* fatbin, size_t size) {
  std::vector<Entry> entries;
  size_t at = kFatbinHeader;
  while (at + 64 <= size) {
    Entry e;
    e.offset = at;
    e.kind = Read<uint16_t>(fatbin + at);
    e.header = Read<uint32_t>(fatbin + at + 4);
    e.payload = Read<uint64_t>(fatbin + at + 8);
    e.compressed = Read<uint32_t>(fatbin + at + 16);
    e.arch = Read<uint32_t>(fatbin + at + 28);
    e.raw = Read<uint64_t>(fatbin + at + 56);
    const size_t left = size - at;
    if (e.header < 64 || e.header > left || e.payload == 0 || e.payload > left - e.header) break;
    entries.push_back(e);
    at += e.header + static_cast<size_t>(e.payload);
  }
  return entries;
}

// Decompresses one raw LZ4 block, which is how NVIDIA stores the PTX.
bool Lz4(const uint8_t* src, size_t src_size, std::string& dst, size_t dst_size) {
  dst.clear();
  dst.reserve(dst_size);
  size_t in = 0;
  const auto extend = [&](size_t& length) {
    uint8_t more = 255;
    while (more == 255) {
      if (in >= src_size) return false;
      more = src[in++];
      length += more;
    }
    return true;
  };
  while (in < src_size) {
    const uint8_t token = src[in++];
    size_t literals = token >> 4;
    if (literals == 15 && !extend(literals)) return false;
    if (literals > src_size - in || literals > dst_size - dst.size()) return false;
    dst.append(reinterpret_cast<const char*>(src + in), literals);
    in += literals;
    if (in == src_size) break;
    if (src_size - in < 2) return false;
    const size_t back = Read<uint16_t>(src + in);
    in += 2;
    size_t match = token & 15;
    if (match == 15 && !extend(match)) return false;
    match += 4;
    if (back == 0 || back > dst.size() || match > dst_size - dst.size()) return false;
    for (size_t i = 0; i < match; ++i) dst.push_back(dst[dst.size() - back]);
  }
  return dst.size() == dst_size;
}

bool Text(const uint8_t* fatbin, const Entry& e, std::string& out) {
  const uint8_t* payload = fatbin + e.offset + e.header;
  if (e.compressed != 0) {
    return e.compressed <= e.payload && Lz4(payload, e.compressed, out, static_cast<size_t>(e.raw));
  }
  out.assign(reinterpret_cast<const char*>(payload), static_cast<size_t>(e.payload));
  return true;
}

std::string EntryName(const std::string& ptx) {
  constexpr std::string_view kEntry = ".entry ";
  const size_t at = ptx.find(kEntry);
  if (at == std::string::npos) return {};
  const size_t start = at + kEntry.size();
  const size_t end = ptx.find('(', start);
  if (end == std::string::npos || end - start > 200) return {};
  return ptx.substr(start, end - start);
}

std::string WithoutName(const std::string& ptx, const std::string& name) {
  std::string out;
  out.reserve(ptx.size());
  size_t at = 0;
  for (size_t hit; (hit = ptx.find(name, at)) != std::string::npos; at = hit + name.size()) {
    out.append(ptx, at, hit - at);
  }
  return out.append(ptx, at);
}

uint64_t Fnv1a(const std::string& text) {
  uint64_t hash = 0xcbf29ce484222325;
  for (const char c : text) hash = (hash ^ static_cast<uint8_t>(c)) * 0x100000001b3;
  return hash;
}

bool Has(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }

// Recognizes the kernel by what it works on: the two motion fields it builds, and
// an RTX 50 version that reads t as a float at offset 32 of the parameters.
bool IsTimingKernel(const std::string& rtx40, const std::string& rtx50, const std::string& name) {
  for (const auto* ptx : {&rtx40, &rtx50}) {
    if (!Has(*ptx, " Shared_Prev2Curr[") || !Has(*ptx, " Shared_Curr2Prev[")) return false;
  }
  const std::string parameters = ".param .align 8 .b8 " + name + "_param_0[144]";
  return Has(rtx40, parameters) && Has(rtx50, parameters) && !Has(rtx40, "[" + name + "_param_0+32]") &&
         Has(rtx50, "ld.param.f32 %f1, [" + name + "_param_0+32];");
}

// Swaps the 0.5 multiplies for t. The first half of them builds the field from
// the newer frame back to the older one, which is 1 - t away; the second half
// builds the other direction, which is t away. The three registers are scratch
// that the kernel is finished with by the label the new lines go after.
bool EditRtx40(const Kernel& kernel, std::string& out, std::string& why) {
  const std::string& ptx = kernel.rtx40;
  const size_t label = ptx.find("$L__BB0_3:");
  const size_t line_end = label == std::string::npos ? label : ptx.find('\n', label);
  if (line_end == std::string::npos) {
    why = "the insertion point is missing";
    return false;
  }

  std::vector<size_t> halves;
  for (size_t at = ptx.find(kHalf, line_end); at != std::string::npos; at = ptx.find(kHalf, at + 1)) {
    const size_t line = ptx.rfind('\n', at) + 1;
    if (ptx.compare(line, 12, "mul.ftz.f32 ") == 0) halves.push_back(at);
  }
  if (halves.size() != kHalfMultiplies) {
    why = "found " + std::to_string(halves.size()) + " blend constants instead of " + std::to_string(kHalfMultiplies);
    return false;
  }

  out.assign(ptx, 0, line_end + 1);
  out += "ld.param.f32 %f134, [" + kernel.name + "_param_0+32];\r\n";
  out += "mov.f32 %f135, 0f3F800000;\r\n";
  out += "sub.ftz.f32 %f136, %f135, %f134;\r\n";
  size_t from = line_end + 1;
  for (size_t i = 0; i < halves.size(); ++i) {
    out.append(ptx, from, halves[i] - from);
    out += i < halves.size() / 2 ? "%f136;" : "%f134;";
    from = halves[i] + kHalf.size();
  }
  out.append(ptx, from);
  return true;
}

bool RetargetRtx50(const Kernel& kernel, std::string& out, std::string& why) {
  constexpr std::string_view kTarget = ".target sm_120";
  const size_t at = kernel.rtx50.find(kTarget);
  if (at == std::string::npos) {
    why = "the RTX 50 kernel has no sm_120 target line";
    return false;
  }
  out = kernel.rtx50;
  out.replace(at, kTarget.size(), ".target sm_89");
  return true;
}

}  // namespace

bool Find(const pe::Image& image, Kernel& out, std::string& why) {
  std::map<uint64_t, std::vector<uint8_t*>> fatbins;
  image.ForEachSection(false, [&](uint8_t* start, size_t length) {
    for (size_t at = 0; at + 8 <= length; at += 8) {
      const auto value = Read<uint64_t>(start + at);
      if (!image.Contains(value, kFatbinHeader)) continue;
      if (Read<uint32_t>(reinterpret_cast<const uint8_t*>(value)) == kFatbinMagic) fatbins[value].push_back(start + at);
    }
  });
  if (fatbins.empty()) {
    why = "it has no GPU programs";
    return false;
  }

  size_t found = 0;
  for (auto& [address, pointers] : fatbins) {
    const auto* fatbin = reinterpret_cast<const uint8_t*>(address);
    const auto size = Read<uint64_t>(fatbin + 8);
    if (size > image.size || !image.Contains(address, static_cast<size_t>(size) + kFatbinHeader)) continue;
    const size_t total = static_cast<size_t>(size) + kFatbinHeader;

    Entry rtx40, rtx50;
    for (const Entry& e : Entries(fatbin, total)) {
      // The size limits only save time. This kernel is about 90 to 100 KB.
      if (e.kind != kKindPtx || e.raw < 40'000 || e.raw > 400'000) continue;
      if (e.arch == kRtx40Arch) rtx40 = e;
      if (e.arch == kRtx50Arch) rtx50 = e;
    }
    if (rtx40.offset == 0 || rtx50.offset == 0) continue;

    Kernel kernel;
    if (!Text(fatbin, rtx40, kernel.rtx40) || !Text(fatbin, rtx50, kernel.rtx50)) continue;
    kernel.name = EntryName(kernel.rtx40);
    if (kernel.name.empty() || kernel.name != EntryName(kernel.rtx50)) continue;
    if (!IsTimingKernel(kernel.rtx40, kernel.rtx50, kernel.name)) continue;

    const std::string nameless = WithoutName(kernel.rtx40, kernel.name);
    kernel.known = nameless.size() == kKnownLength && Fnv1a(nameless) == kKnownHash;
    kernel.fatbin = fatbin;
    kernel.fatbin_size = total;
    kernel.entry = rtx40.offset;
    kernel.pointers = std::move(pointers);
    out = std::move(kernel);
    ++found;
  }
  if (found != 1) {
    why = found == 0 ? "its timing kernel wasn't found" : "more than one kernel looks like the timing kernel";
    return false;
  }
  return true;
}

bool Build(const Kernel& kernel, Method method, std::vector<uint8_t>& out, Method& used, std::string& why) {
  used = method == Method::kAuto ? (kernel.known ? Method::kEdit : Method::kRtx50) : method;
  if (used == Method::kEdit && !kernel.known) {
    why = "the RTX 40 timing kernel has changed";
    return false;
  }
  std::string ptx;
  if (!(used == Method::kEdit ? EditRtx40(kernel, ptx, why) : RetargetRtx50(kernel, ptx, why))) return false;

  // The fatbin ends after this entry, which drops the compiled RTX 40 binary that
  // follows it. With that gone, the driver has to compile the PTX.
  const uint32_t header = Read<uint32_t>(kernel.fatbin + kernel.entry + 4);
  const size_t payload = (ptx.size() / 8 + 1) * 8;  // always leaves a terminating zero
  out.assign(kernel.fatbin, kernel.fatbin + kernel.entry + header);
  out.resize(kernel.entry + header + payload, 0);
  std::memcpy(out.data() + kernel.entry + header, ptx.data(), ptx.size());
  Store<uint64_t>(out, 8, out.size() - kFatbinHeader);
  Store<uint64_t>(out, kernel.entry + 8, payload);
  Store<uint32_t>(out, kernel.entry + 16, 0);
  Store<uint64_t>(out, kernel.entry + 40, kFlagsUncompressed);
  Store<uint64_t>(out, kernel.entry + 56, 0);
  return true;
}

}  // namespace timing
