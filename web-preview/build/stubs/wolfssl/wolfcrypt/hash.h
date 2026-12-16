#pragma once

#include "aes.h"
#include "web_crypto.h"

inline int wc_Sha256Hash(const byte* data, word32 len, byte* out) {
  web_crypto::sha256(data, len, out);
  return 0;
}
