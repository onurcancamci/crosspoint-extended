// Host/libc compatibility helpers forced into every browser translation unit.
#pragma once

#include <limits.h>

// musl/Emscripten exposes PAGE_SIZE from <limits.h>; firmware sources use the
// identifier for their own constants.
#ifdef PAGE_SIZE
#undef PAGE_SIZE
#endif
