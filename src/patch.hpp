// A group of memory writes that either all apply or all get undone.
#pragma once

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <vector>

class PatchSet {
 public:
  void Add(uint8_t* at, const void* bytes, size_t length) {
    const auto* source = static_cast<const uint8_t*>(bytes);
    writes_.push_back({at, {at, at + length}, {source, source + length}});
  }

  bool Commit() {
    for (size_t i = 0; i < writes_.size(); ++i) {
      if (Put(writes_[i].at, writes_[i].after)) continue;
      while (i > 0) {
        --i;
        Put(writes_[i].at, writes_[i].before);
      }
      return false;
    }
    return true;
  }

  void Revert() {
    for (auto it = writes_.rbegin(); it != writes_.rend(); ++it) Put(it->at, it->before);
    writes_.clear();
  }

  size_t Size() const { return writes_.size(); }

 private:
  struct Write {
    uint8_t* at;
    std::vector<uint8_t> before, after;
  };

  static bool Put(uint8_t* at, const std::vector<uint8_t>& bytes) {
    MEMORY_BASIC_INFORMATION info = {};
    if (VirtualQuery(at, &info, sizeof(info)) == 0) return false;
    constexpr DWORD kCode = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    DWORD old = 0;
    if (!VirtualProtect(at, bytes.size(), (info.Protect & kCode) ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE, &old)) {
      return false;
    }
    std::memcpy(at, bytes.data(), bytes.size());
    VirtualProtect(at, bytes.size(), old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, bytes.size());
    return true;
  }

  std::vector<Write> writes_;
};
