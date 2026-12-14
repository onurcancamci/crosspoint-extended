#pragma once

#include "CalcBuiltins.h"

namespace calc {

constexpr int kMaxHistoryEntries = 50;
constexpr int kHistoryExprBytes = 128;
constexpr int kHistoryResultBytes = 48;

struct HistoryEntry {
  char expression[kHistoryExprBytes];
  char result[kHistoryResultBytes];
};

struct CalcConfig {
  AngleMode angleMode = AngleMode::Degrees;
  double xmin = -6.0;
  double xmax = 6.0;
  double ymin = -4.0;
  double ymax = 4.0;
};

bool loadConfig(CalcConfig& config);
void saveConfig(const CalcConfig& config);
int loadHistory(HistoryEntry* entries, int capacity);
void saveHistory(const HistoryEntry* entries, int count);

}  // namespace calc
