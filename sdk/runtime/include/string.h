#pragma once

// Minimal freestanding C string/memory runtime for CrossPoint SD-card apps.
// Declarations match the C library so ordinary app and framework sources can
// include <string.h> without linking the firmware's libc.

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void* memcpy(void* dst, const void* src, size_t count);
void* memmove(void* dst, const void* src, size_t count);
void* memset(void* dst, int value, size_t count);
int memcmp(const void* lhs, const void* rhs, size_t count);
void* memchr(const void* ptr, int value, size_t count);

size_t strlen(const char* text);
size_t strnlen(const char* text, size_t maxLength);
int strcmp(const char* lhs, const char* rhs);
int strncmp(const char* lhs, const char* rhs, size_t count);
char* strcpy(char* dst, const char* src);
char* strncpy(char* dst, const char* src, size_t count);
char* strcat(char* dst, const char* src);
char* strncat(char* dst, const char* src, size_t count);
char* strchr(const char* text, int character);
char* strrchr(const char* text, int character);
char* strstr(const char* haystack, const char* needle);
size_t strspn(const char* text, const char* accept);
size_t strcspn(const char* text, const char* reject);

#ifdef __cplusplus
}
#endif
