#include "CalcAlloc.h"

#include <cstdlib>

#if defined(ESP_PLATFORM)
#include <HalMemory.h>
#include <Logging.h>
#endif

namespace calc {
namespace {

#if defined(ESP_PLATFORM)
// Reserved for screen, storage and next-activity allocations when the C3
// baseline has no PSRAM to absorb calculator buffers.
constexpr size_t kInternalHeapReserveBytes = 12 * 1024;
#endif

#if !defined(ESP_PLATFORM)
size_t roundUp(const size_t bytes, const size_t alignment) {
  if (alignment <= 1) return bytes;
  const size_t remainder = bytes % alignment;
  return remainder == 0 ? bytes : bytes + (alignment - remainder);
}
#endif

}  // namespace

void* calcAllocateAligned(const size_t bytes, const size_t alignment) {
  if (bytes == 0) return nullptr;
#if defined(ESP_PLATFORM)
  void* pointer = HalMemory::allocateAligned(bytes, alignment, kInternalHeapReserveBytes);
  if (pointer == nullptr) {
    LOG_ERR("CALC", "alloc %u bytes failed (align=%u)", static_cast<unsigned>(bytes),
            static_cast<unsigned>(alignment));
  }
  return pointer;
#else
  return std::aligned_alloc(alignment, roundUp(bytes, alignment));
#endif
}

void calcFreeAligned(void* pointer) {
  if (pointer == nullptr) return;
#if defined(ESP_PLATFORM)
  HalMemory::freeAligned(pointer);
#else
  std::free(pointer);
#endif
}

}  // namespace calc
