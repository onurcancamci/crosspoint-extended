#pragma once

#include <cstddef>

#include "CalcArena.h"
#include "CalcValue.h"

namespace calc {

// Formats any Value kind. `workspace` may be null for scalar values.
int formatValue(const Value& value, const ValueWorkspace* workspace, char* out, size_t size,
                const NumberFormatSettings& settings);

}  // namespace calc
