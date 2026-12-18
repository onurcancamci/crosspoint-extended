// Minimal freestanding C string/memory runtime linked into every CrossPoint
// app. Compiler generated memory/string helpers resolve here instead of the
// firmware's libc.
#include <stddef.h>
#include <stdint.h>

void* memset(void* dst, int value, size_t count) {
  uint8_t* out = (uint8_t*)dst;
  for (size_t i = 0; i < count; ++i) out[i] = (uint8_t)value;
  return dst;
}

void* memcpy(void* dst, const void* src, size_t count) {
  uint8_t* out = (uint8_t*)dst;
  const uint8_t* in = (const uint8_t*)src;
  for (size_t i = 0; i < count; ++i) out[i] = in[i];
  return dst;
}

void* memmove(void* dst, const void* src, size_t count) {
  uint8_t* out = (uint8_t*)dst;
  const uint8_t* in = (const uint8_t*)src;
  if (out < in) {
    for (size_t i = 0; i < count; ++i) out[i] = in[i];
  } else if (out > in) {
    for (size_t i = count; i > 0; --i) out[i - 1] = in[i - 1];
  }
  return dst;
}

int memcmp(const void* lhs, const void* rhs, size_t count) {
  const uint8_t* a = (const uint8_t*)lhs;
  const uint8_t* b = (const uint8_t*)rhs;
  for (size_t i = 0; i < count; ++i) {
    if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
  }
  return 0;
}

void* memchr(const void* ptr, int value, size_t count) {
  const uint8_t* bytes = (const uint8_t*)ptr;
  const uint8_t target = (uint8_t)value;
  for (size_t i = 0; i < count; ++i) {
    if (bytes[i] == target) return (void*)(bytes + i);
  }
  return NULL;
}

size_t strlen(const char* text) {
  size_t length = 0;
  while (text[length] != '\0') ++length;
  return length;
}

size_t strnlen(const char* text, size_t maxLength) {
  size_t length = 0;
  while (length < maxLength && text[length] != '\0') ++length;
  return length;
}

int strcmp(const char* lhs, const char* rhs) {
  while (*lhs != '\0' && *lhs == *rhs) {
    ++lhs;
    ++rhs;
  }
  const unsigned char a = (unsigned char)*lhs;
  const unsigned char b = (unsigned char)*rhs;
  return a == b ? 0 : (a < b ? -1 : 1);
}

int strncmp(const char* lhs, const char* rhs, size_t count) {
  size_t i = 0;
  while (i < count && lhs[i] != '\0' && lhs[i] == rhs[i]) ++i;
  if (i == count) return 0;
  const unsigned char a = (unsigned char)lhs[i];
  const unsigned char b = (unsigned char)rhs[i];
  return a == b ? 0 : (a < b ? -1 : 1);
}

char* strcpy(char* dst, const char* src) {
  char* out = dst;
  while ((*out++ = *src++) != '\0') {
  }
  return dst;
}

char* strncpy(char* dst, const char* src, size_t count) {
  size_t i = 0;
  for (; i < count && src[i] != '\0'; ++i) dst[i] = src[i];
  for (; i < count; ++i) dst[i] = '\0';
  return dst;
}

char* strcat(char* dst, const char* src) {
  char* out = dst;
  while (*out != '\0') ++out;
  while ((*out++ = *src++) != '\0') {
  }
  return dst;
}

char* strncat(char* dst, const char* src, size_t count) {
  char* out = dst;
  while (*out != '\0') ++out;
  size_t i = 0;
  for (; i < count && src[i] != '\0'; ++i) out[i] = src[i];
  out[i] = '\0';
  return dst;
}

char* strchr(const char* text, int character) {
  const char target = (char)character;
  for (;;) {
    if (*text == target) return (char*)text;
    if (*text == '\0') return NULL;
    ++text;
  }
}

char* strrchr(const char* text, int character) {
  const char target = (char)character;
  const char* last = NULL;
  for (;;) {
    if (*text == target) last = text;
    if (*text == '\0') return (char*)last;
    ++text;
  }
}

char* strstr(const char* haystack, const char* needle) {
  if (*needle == '\0') return (char*)haystack;
  const size_t needleLength = strlen(needle);
  for (const char* p = haystack; *p != '\0'; ++p) {
    if (*p == *needle && strncmp(p, needle, needleLength) == 0) return (char*)p;
  }
  return NULL;
}

size_t strspn(const char* text, const char* accept) {
  size_t count = 0;
  while (text[count] != '\0' && strchr(accept, text[count]) != NULL) ++count;
  return count;
}

size_t strcspn(const char* text, const char* reject) {
  size_t count = 0;
  while (text[count] != '\0' && strchr(reject, text[count]) == NULL) ++count;
  return count;
}

int isdigit(int c) { return c >= '0' && c <= '9'; }
int isspace(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
int isupper(int c) { return c >= 'A' && c <= 'Z'; }
int islower(int c) { return c >= 'a' && c <= 'z'; }
int isalpha(int c) { return isupper(c) || islower(c); }
int isalnum(int c) { return isalpha(c) || isdigit(c); }
int isxdigit(int c) { return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
int toupper(int c) { return islower(c) ? c - 'a' + 'A' : c; }
int tolower(int c) { return isupper(c) ? c - 'A' + 'a' : c; }
