#include "ToyboxSeed.h"

#include <crosspoint_apps/cp_app_support.h>

namespace toybox {

uint32_t seed() {
  // Knuth's multiplicative constant. Two games started a millisecond apart
  // otherwise begin with adjacent states, and an xorshift seeded with adjacent
  // values takes a while to look different.
  constexpr uint32_t kMix = 2654435761u;
  const uint32_t value = cpapp::millis() * kMix + 1u;
  // An xorshift seeded with zero is stuck at zero forever, and cp_millis() can
  // be zero for the first millisecond after boot.
  return value == 0 ? kMix : value;
}

}  // namespace toybox
