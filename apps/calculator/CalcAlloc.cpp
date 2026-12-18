#include "CalcAlloc.h"

#include <cstdlib>

#if defined(__XTENSA__)
#include <crosspoint_apps/cp_app.h>

#include <cstdio>
#endif

namespace calc {
namespace {

#if defined(__XTENSA__)
// Calculator workspaces and scratch live in PSRAM when available, falling back
// to internal RAM. Every block records the host allocation pointer immediately
// before the aligned address so cp_free() can release it.
void* allocateAlignedFromHost(const size_t bytes, const size_t alignment) {
  size_t align = alignment < sizeof(void*) ? sizeof(void*) : alignment;
  if (align == 0 || (align & (align - 1)) != 0) return nullptr;
  if (bytes > static_cast<size_t>(-1) - align - sizeof(void*)) return nullptr;
  const size_t total = bytes + align + sizeof(void*);
  if (total > 0xffffffffu) return nullptr;
  void* raw = cp_malloc_psram(static_cast<uint32_t>(total));
  if (raw == nullptr) raw = cp_malloc_internal(static_cast<uint32_t>(total));
  if (raw == nullptr) return nullptr;
  const uintptr_t base = reinterpret_cast<uintptr_t>(raw) + sizeof(void*);
  const uintptr_t aligned = (base + align - 1) & ~(static_cast<uintptr_t>(align) - 1);
  reinterpret_cast<void**>(aligned)[-1] = raw;
  return reinterpret_cast<void*>(aligned);
}
#else
size_t roundUp(const size_t bytes, const size_t alignment) {
  if (alignment <= 1) return bytes;
  const size_t remainder = bytes % alignment;
  return remainder == 0 ? bytes : bytes + (alignment - remainder);
}
#endif

}  // namespace

void* calcAllocateAligned(const size_t bytes, const size_t alignment) {
  if (bytes == 0) return nullptr;
#if defined(__XTENSA__)
  void* pointer = allocateAlignedFromHost(bytes, alignment);
  if (pointer == nullptr) {
    char message[64];
    std::snprintf(message, sizeof(message), "alloc %u bytes failed (align=%u)", static_cast<unsigned>(bytes),
                  static_cast<unsigned>(alignment));
    cp_log(CP_LOG_ERROR, "CALC", message);
  }
  return pointer;
#else
  return std::aligned_alloc(alignment, roundUp(bytes, alignment));
#endif
}

void calcFreeAligned(void* pointer) {
  if (pointer == nullptr) return;
#if defined(__XTENSA__)
  void** slot = reinterpret_cast<void**>(pointer) - 1;
  cp_free(*slot);
#else
  std::free(pointer);
#endif
}

}  // namespace calc
