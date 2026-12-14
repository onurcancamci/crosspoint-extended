#pragma once

#include <cstddef>

#include "CalcStorage.h"

namespace calc {

bool parseConfigText(const char* text, CalcConfig& out);
int formatConfigText(const CalcConfig& config, char* out, size_t size);
int parseHistoryText(const char* text, size_t length, HistoryEntry* entries, int capacity);

}  // namespace calc
