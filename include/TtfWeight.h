#pragma once

// Fork-local runtime synthetic embolden for direct TTF/OTF/TTC fonts.
//
// The seven persisted steps map to FreeType's outline embolden in 26.6 pixels.
// This is a stopgap until upstream provides native font-weight control; see
// AGENTS.md for the upstream-supersession rule.
#include <cstdint>

namespace ttf_weight {

inline constexpr int32_t kOffsets26_6[] = {-32, -16, 0, 16, 32, 48, 64};
inline constexpr uint8_t kStepCount = sizeof(kOffsets26_6) / sizeof(kOffsets26_6[0]);
inline constexpr uint8_t kDefaultStep = 2;

constexpr int32_t offset26_6ForStep(const uint8_t step) {
  return step < kStepCount ? kOffsets26_6[step] : kOffsets26_6[kDefaultStep];
}

// Extends a content-key hash with a nonzero embolden offset. Offset 0 leaves
// the seed untouched so default rendering keeps the existing cache IDs.
inline uint32_t mixIntoContentKey(const uint32_t hash, const int32_t offset) {
  if (offset == 0) return hash;
  const uint32_t bytes = static_cast<uint32_t>(offset);
  uint32_t out = hash;
  for (int shift = 0; shift < 32; shift += 8) {
    out ^= (bytes >> shift) & 0xFFu;
    out *= 16777619u;
  }
  return out;
}

}  // namespace ttf_weight

// Current persisted Reader setting converted to FreeType 26.6 outline units.
int32_t ttfWeightOffset26_6();
