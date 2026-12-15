#include "HalMemory.h"

#include <esp_heap_caps.h>

#include <cstdint>

namespace {
HalMemory::HeapStats readHeapStats(uint32_t capabilities) {
  return {heap_caps_get_free_size(capabilities), heap_caps_get_total_size(capabilities),
          heap_caps_get_minimum_free_size(capabilities), heap_caps_get_largest_free_block(capabilities)};
}
}  // namespace

HalMemory::HeapStats HalMemory::getDefaultHeap() { return readHeapStats(MALLOC_CAP_DEFAULT); }

HalMemory::HeapStats HalMemory::getInternalHeap() { return readHeapStats(MALLOC_CAP_INTERNAL); }

HalMemory::HeapStats HalMemory::getPsramHeap() { return readHeapStats(MALLOC_CAP_SPIRAM); }

void HalMemory::PsramDeleter::operator()(uint8_t* buffer) const { heap_caps_free(buffer); }

HalMemory::PsramBuffer HalMemory::allocatePsram(size_t bytes) {
  // Capability allocation is required to keep image caches out of internal RAM;
  // the owning handle releases this block through the matching heap API.
  return PsramBuffer(static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
}

void* HalMemory::allocateAligned(size_t bytes, size_t alignment, size_t internalReserveBytes) {
  if (bytes == 0 || alignment == 0) return nullptr;
  const size_t remainder = bytes % alignment;
  const size_t alignedBytes = remainder == 0 ? bytes : bytes + (alignment - remainder);
  if (getPsramHeap().totalBytes > 0) {
    return heap_caps_aligned_alloc(alignment, alignedBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  }
  const HeapStats internal = getInternalHeap();
  if (internal.largestBlockBytes < alignedBytes || internal.freeBytes < alignedBytes + internalReserveBytes) {
    return nullptr;
  }
  return heap_caps_aligned_alloc(alignment, alignedBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void HalMemory::freeAligned(void* pointer) {
  if (pointer != nullptr) heap_caps_free(pointer);
}
