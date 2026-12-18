#pragma once

// Subset of stdio sufficient for apps and framework code: bounded formatting
// and parsing. File I/O goes through the cp_storage_* host API instead.

#include <stdarg.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int vsnprintf(char* out, size_t size, const char* format, va_list args);
int snprintf(char* out, size_t size, const char* format, ...);
int vsprintf(char* out, const char* format, va_list args);
int sprintf(char* out, const char* format, ...);

int vsscanf(const char* input, const char* format, va_list args);
int sscanf(const char* input, const char* format, ...);

#ifdef __cplusplus
}
#endif
