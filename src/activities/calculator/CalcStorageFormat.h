#pragma once

#include <cstddef>

#include "CalcStorage.h"

namespace calc {

bool parseConfigText(const char* text, CalcConfig& out);
int formatConfigText(const CalcConfig& config, char* out, size_t size);
int parseHistoryText(const char* text, size_t length, HistoryEntry* entries, int capacity);

constexpr int kMaxSavedDefinitions = 80;
constexpr int kMaxSavedDefinitionBytes = 192;

struct SavedDefinitionsView {
  int count = 0;
  int start[kMaxSavedDefinitions] = {};
  int length[kMaxSavedDefinitions] = {};
  bool function[kMaxSavedDefinitions] = {};
};

bool parseVarsText(const char* text, size_t length, SavedDefinitionsView& out);

}  // namespace calc
