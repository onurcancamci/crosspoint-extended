#pragma once

// Internal allocation/runtime hooks implemented by sdk/runtime/cp_app_runtime.cpp.
// They use the host's cp_malloc_psram / cp_malloc_internal / cp_free calls so
// every allocation remains visible to the host and is released on app exit.

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void* cp_runtime_alloc(size_t size);
void* cp_runtime_alloc_aligned(size_t size, size_t alignment);
void* cp_runtime_realloc(void* pointer, size_t size);
void cp_runtime_free(void* pointer);
size_t cp_runtime_alloc_size(const void* pointer);

#ifdef __cplusplus
}
#endif
