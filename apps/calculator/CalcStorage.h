#pragma once

#include "CalcBuiltins.h"
#include "CalcEditor.h"

namespace calc {

constexpr int kMaxHistoryEntries = 50;
constexpr int kHistoryExprBytes = kMaxExprBytes + 1;
constexpr int kHistoryResultBytes = 96;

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
  NumberFormatSettings format;
  bool graphGrid = true;
};

struct EvalContext;
struct Ast;
struct EngineResult;

void ensureStorage();
bool loadConfig(CalcConfig& config);
void saveConfig(const CalcConfig& config);
// Returns the entry count, 0 when absent, or -1 when an existing file cannot be read or parsed.
int loadHistory(HistoryEntry* entries, int capacity);
void saveHistory(const HistoryEntry* entries, int count);
bool loadVars(EvalContext& context, Ast& ast, EngineResult& scratch);
void saveVars(const EvalContext& context);

}  // namespace calc
