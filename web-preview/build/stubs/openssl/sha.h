#pragma once

#include <cstddef>

#include "web_crypto.h"

inline unsigned char* SHA1(const unsigned char* data, size_t len, unsigned char* out) {
  web_crypto::sha1(data, len, out);
  return out;
}
inline unsigned char* SHA256(const unsigned char* data, size_t len, unsigned char* out) {
  web_crypto::sha256(data, len, out);
  return out;
}
