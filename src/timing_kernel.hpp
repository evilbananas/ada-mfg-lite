// The timing fix: makes each generated frame land at its own point in time.
//
// nvngx_dlssg.dll carries its GPU programs as "fatbins", each holding PTX (text)
// for RTX 40 (sm_89) and RTX 50 (sm_120) plus a compiled RTX 40 binary. One of
// them, EstimateIntermMvecsScatter, moves the motion vectors to the generated
// frame's position. The RTX 50 PTX reads that position, t, from the kernel's
// parameters. The RTX 40 PTX multiplies by a constant 0.5, so at 4x all three
// generated frames show the same halfway moment.
//
// dashdogy found this and worked out the fix (RTX40MFG-Unlock, MIT). This is
// based on Dreamt's implementation of it (MFGAdaUnlock-RenoDx, MIT).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "pe.hpp"

namespace timing {

enum class Method {
  kAuto,   // kEdit when the RTX 40 kernel is one we know, otherwise kRtx50
  kEdit,   // replace the constants in the RTX 40 PTX
  kRtx50,  // build NVIDIA's RTX 50 PTX for RTX 40
};

struct Kernel {
  std::string name;
  const uint8_t* fatbin = nullptr;
  size_t fatbin_size = 0;
  size_t entry = 0;                // offset of the sm_89 PTX entry in the fatbin
  std::string rtx40, rtx50;        // PTX text
  bool known = false;              // rtx40 is the exact program kEdit was written for
  std::vector<uint8_t*> pointers;  // every place in the DLL that points to the fatbin
};

// Returns false and sets `why` when the DLL has no kernel we recognize.
bool Find(const pe::Image& image, Kernel& out, std::string& why);

// Builds the replacement fatbin. `used` is the method that was picked for kAuto.
bool Build(const Kernel& kernel, Method method, std::vector<uint8_t>& out, Method& used, std::string& why);

}  // namespace timing
