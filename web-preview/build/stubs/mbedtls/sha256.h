#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "web_crypto.h"

struct mbedtls_sha256_context {
  web_crypto::Sha256 ctx;
  bool started = false;
};

inline void mbedtls_sha256_init(mbedtls_sha256_context* ctx) {
  if (ctx) {
    ctx->ctx.init();
    ctx->started = true;
  }
}
inline int mbedtls_sha256_starts(mbedtls_sha256_context* ctx, int) {
  if (ctx) {
    ctx->ctx.init();
    ctx->started = true;
  }
  return 0;
}
inline int mbedtls_sha256_update(mbedtls_sha256_context* ctx, const unsigned char* input, size_t ilen) {
  if (!ctx || !input) return 0;
  ctx->ctx.update(input, ilen);
  return 0;
}
inline int mbedtls_sha256_finish(mbedtls_sha256_context* ctx, unsigned char output[32]) {
  if (!output) return 0;
  if (ctx)
    ctx->ctx.final(output);
  else
    std::memset(output, 0, 32);
  return 0;
}
inline void mbedtls_sha256_free(mbedtls_sha256_context*) {}
inline int mbedtls_sha256(const unsigned char* input, size_t ilen, unsigned char output[32], int is224) {
  if (is224 != 0 || !output || (!input && ilen != 0)) return -1;
  web_crypto::sha256(input, ilen, output);
  return 0;
}
