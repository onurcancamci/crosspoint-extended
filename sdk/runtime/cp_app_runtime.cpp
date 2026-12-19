// Freestanding C++ allocation/runtime support for CrossPoint apps. Every
// allocation is made in PSRAM through the host's cp_malloc_psram ABI and
// released with cp_free, so the host can account for and reclaim app memory on
// exit. Internal DRAM is never used as a fallback.
#include <cp_app_runtime.h>
#include <crosspoint_apps/cp_app.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <new>

namespace {

constexpr uint32_t kAllocMagic = 0xC0A11C00u;

struct alignas(16) AllocHeader {
  uint32_t magic;
  uint32_t size;
  void* raw;
  uint32_t reserved;
};

static_assert(sizeof(AllocHeader) <= 32, "allocation header unexpectedly large");

void* allocate_from_host(const size_t bytes, const size_t alignment) {
  const size_t align = alignment < 16 ? 16 : alignment;
  if (align == 0 || (align & (align - 1)) != 0) return nullptr;
  const size_t total = bytes + align + sizeof(AllocHeader);
  if (total < bytes) return nullptr;
  const uint32_t request = total > 0xffffffffu ? 0xffffffffu : static_cast<uint32_t>(total);
  void* const raw = cp_malloc_psram(request);
  if (raw == nullptr) return nullptr;
  const uintptr_t base = reinterpret_cast<uintptr_t>(raw) + sizeof(AllocHeader);
  const uintptr_t aligned = (base + align - 1) & ~(static_cast<uintptr_t>(align) - 1);
  AllocHeader* header = reinterpret_cast<AllocHeader*>(aligned - sizeof(AllocHeader));
  header->magic = kAllocMagic;
  header->size = bytes > 0xffffffffu ? 0xffffffffu : static_cast<uint32_t>(bytes);
  header->raw = raw;
  header->reserved = 0;
  return reinterpret_cast<void*>(aligned);
}

AllocHeader* header_for(void* pointer) {
  if (pointer == nullptr) return nullptr;
  AllocHeader* header = reinterpret_cast<AllocHeader*>(reinterpret_cast<uintptr_t>(pointer) - sizeof(AllocHeader));
  if (header->magic != kAllocMagic) return nullptr;
  return header;
}

}  // namespace

extern "C" {

void* cp_runtime_alloc(size_t size) {
  if (size == 0) size = 1;
  return allocate_from_host(size, 16);
}

void* cp_runtime_alloc_aligned(size_t size, size_t alignment) {
  if (size == 0) size = 1;
  return allocate_from_host(size, alignment);
}

void* cp_runtime_realloc(void* pointer, size_t size) {
  if (pointer == nullptr) return cp_runtime_alloc(size);
  if (size == 0) {
    cp_runtime_free(pointer);
    return nullptr;
  }
  AllocHeader* oldHeader = header_for(pointer);
  if (oldHeader == nullptr) return nullptr;
  void* next = cp_runtime_alloc(size);
  if (next == nullptr) return nullptr;
  const size_t copySize = oldHeader->size < size ? oldHeader->size : size;
  if (copySize != 0) memcpy(next, pointer, copySize);
  cp_runtime_free(pointer);
  return next;
}

void cp_runtime_free(void* pointer) {
  if (pointer == nullptr) return;
  AllocHeader* header = header_for(pointer);
  if (header == nullptr) return;
  void* raw = header->raw;
  header->magic = 0;
  cp_free(raw);
}

size_t cp_runtime_alloc_size(const void* pointer) {
  if (pointer == nullptr) return 0;
  AllocHeader* header = reinterpret_cast<AllocHeader*>(reinterpret_cast<uintptr_t>(pointer) - sizeof(AllocHeader));
  if (header->magic != kAllocMagic) return 0;
  return header->size;
}

void* malloc(size_t size) { return cp_runtime_alloc(size); }
void* calloc(size_t count, size_t size) {
  if (count != 0 && size > SIZE_MAX / count) return nullptr;
  const size_t total = count * size;
  void* pointer = cp_runtime_alloc(total);
  if (pointer != nullptr && total != 0) memset(pointer, 0, total);
  return pointer;
}
void* realloc(void* pointer, size_t size) { return cp_runtime_realloc(pointer, size); }
void free(void* pointer) { cp_runtime_free(pointer); }
void* aligned_alloc(size_t alignment, size_t size) { return cp_runtime_alloc_aligned(size, alignment); }

void abort(void) {
  cp_log(CP_LOG_ERROR, "runtime", "abort");
  cp_request_exit(-1);
  for (;;) {
    cp_delay_ms(1000);
  }
}

void exit(int status) {
  cp_request_exit(status);
  for (;;) {
    cp_delay_ms(1000);
  }
}

__attribute__((weak)) void* __dso_handle = nullptr;
int __cxa_atexit(void (*function)(void*), void* argument, void* dso) {
  (void)function;
  (void)argument;
  (void)dso;
  return 0;
}
void __cxa_pure_virtual(void) { abort(); }
void __cxa_deleted_virtual(void) { abort(); }
int __cxa_guard_acquire(uint64_t* guard) {
  (void)guard;
  return 1;
}
void __cxa_guard_release(uint64_t* guard) { (void)guard; }
void __cxa_guard_abort(uint64_t* guard) { (void)guard; }
void __cxa_bad_cast(void) { abort(); }
void __cxa_bad_typeid(void) { abort(); }
void __cxa_throw(void*, void*, void*) { abort(); }
void __cxa_rethrow(void) { abort(); }
void* __cxa_allocate_exception(size_t) { abort(); }
void __cxa_free_exception(void*) {}

}  // extern "C"

void* operator new(size_t size) {
  void* pointer = cp_runtime_alloc(size);
  if (pointer == nullptr) abort();
  return pointer;
}
void* operator new[](size_t size) { return ::operator new(size); }

void* operator new(size_t size, const std::nothrow_t&) noexcept { return cp_runtime_alloc(size); }
void* operator new[](size_t size, const std::nothrow_t&) noexcept { return cp_runtime_alloc(size); }

void* operator new(size_t size, std::align_val_t alignment) {
  void* pointer = cp_runtime_alloc_aligned(size, static_cast<size_t>(alignment));
  if (pointer == nullptr) abort();
  return pointer;
}
void* operator new[](size_t size, std::align_val_t alignment) { return ::operator new(size, alignment); }
void* operator new(size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
  return cp_runtime_alloc_aligned(size, static_cast<size_t>(alignment));
}
void* operator new[](size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
  return cp_runtime_alloc_aligned(size, static_cast<size_t>(alignment));
}

void operator delete(void* pointer) noexcept { cp_runtime_free(pointer); }
void operator delete[](void* pointer) noexcept { cp_runtime_free(pointer); }
void operator delete(void* pointer, size_t) noexcept { cp_runtime_free(pointer); }
void operator delete[](void* pointer, size_t) noexcept { cp_runtime_free(pointer); }
void operator delete(void* pointer, const std::nothrow_t&) noexcept { cp_runtime_free(pointer); }
void operator delete[](void* pointer, const std::nothrow_t&) noexcept { cp_runtime_free(pointer); }
void operator delete(void* pointer, std::align_val_t) noexcept { cp_runtime_free(pointer); }
void operator delete[](void* pointer, std::align_val_t) noexcept { cp_runtime_free(pointer); }
void operator delete(void* pointer, size_t, std::align_val_t) noexcept { cp_runtime_free(pointer); }
void operator delete[](void* pointer, size_t, std::align_val_t) noexcept { cp_runtime_free(pointer); }
