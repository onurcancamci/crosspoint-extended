#pragma once

#include <cstddef>

#include "web_crypto.h"

struct MD5_CTX {
  web_crypto::Md5 ctx;
};

inline int MD5_Init(MD5_CTX* ctx) {
  if (!ctx) return 0;
  ctx->ctx.init();
  return 1;
}
inline int MD5_Update(MD5_CTX* ctx, const void* data, size_t len) {
  if (!ctx || !data) return 0;
  ctx->ctx.update(static_cast<const uint8_t*>(data), len);
  return 1;
}
inline int MD5_Final(unsigned char out[16], MD5_CTX* ctx) {
  if (!ctx || !out) return 0;
  ctx->ctx.final(out);
  return 1;
}
