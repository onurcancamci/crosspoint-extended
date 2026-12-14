#pragma once

#include <cstdint>

#include "CalcBuiltins.h"
#include "CalcParser.h"
#include "CalcValue.h"

namespace calc {

constexpr int kMaxVariables = 30;
constexpr int kMaxSolveRoots = 8;
constexpr int kMaxLinearUnknowns = 6;

struct Variable {
  uint32_t symbol = 0;
  double value = 0.0;
};

struct EvalContext {
  AngleMode angleMode = AngleMode::Degrees;
  Variable variables[kMaxVariables];
  int variableCount = 0;
  double ans = 0.0;
  uint32_t rngState = 0x12345678u;

  bool getVariable(uint32_t symbol, double& out) const;
  // Returns false only when the variable table is full.
  bool setVariable(uint32_t symbol, double value);
  void clearVariables() { variableCount = 0; }
};

struct EngineResult {
  bool ok = false;
  StatementKind kind = StatementKind::Expression;
  double value = 0.0;
  uint32_t assignSymbol = 0;
  int rootCount = 0;
  double roots[kMaxSolveRoots] = {};
  int rootVariableCount = 0;
  uint32_t rootVariables[kMaxSolveRoots] = {};
  double solveLo = -10.0;
  double solveHi = 10.0;
  // Caller-owned scratch for the linear system solver so the matrix stays off
  // the ESP32-C3 stack.
  double linearWork[kMaxLinearUnknowns][kMaxLinearUnknowns + 1] = {};
  ErrorInfo error{};
};

// Parses and evaluates one statement. The AST workspace is owned by the caller
// (Activity or test) so the engine performs no heap allocation.
bool evaluateStatement(const char* text, int length, EvalContext& context, Ast& ast, EngineResult& result);

// Evaluates a parsed node. Exposed for parser/evaluator tests.
bool evaluateNode(const Ast& ast, uint8_t nodeIndex, EvalContext& context, double& value, ErrorInfo& error);

}  // namespace calc
