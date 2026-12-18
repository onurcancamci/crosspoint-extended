#pragma once

#include <cstdint>

#include "CalcArena.h"
#include "CalcBuiltins.h"
#include "CalcParser.h"
#include "CalcValue.h"

namespace calc {

constexpr int kMaxVariables = 64;
constexpr int kMaxSolveRoots = 30;
constexpr int kMaxUserFunctions = 16;
constexpr int kMaxFunctionParams = 4;
constexpr int kMaxUserBodyBytes = 160;
constexpr int kMaxUserCallDepth = 4;

struct Variable {
  uint32_t symbol = 0;
  char name[kMaxNameLength + 1] = {};
  Value value;
};

struct UserFunction {
  char name[kMaxNameLength + 1] = {};
  uint8_t paramCount = 0;
  char params[kMaxFunctionParams][kMaxNameLength + 1] = {};
  char body[kMaxUserBodyBytes + 1] = {};
  uint8_t symbol = 0;
  bool used = false;
};

struct EvalContext {
  AngleMode angleMode = AngleMode::Degrees;
  Variable variables[kMaxVariables];
  int variableCount = 0;
  double ans = 0.0;
  Value ansValue;
  uint32_t rngState = 0x12345678u;
  ValueWorkspace workspace;
  NumberFormatSettings format;
  UserFunction functions[kMaxUserFunctions];
  int functionCount = 0;
  // Allocated lazily on the first user-function call so the activity does not
  // carry four full ASTs while idle.
  CalcArray<Ast> functionFrames;
  uint8_t userCallDepth = 0;
  uint8_t evalDepth = 0;

  bool getVariable(uint32_t symbol, double& out) const;
  bool getVariableValue(const char* name, int length, uint32_t symbol, Value& out) const;
  Variable* findVariable(const char* name, int length, uint32_t symbol);
  // Returns false only when the variable table is full.
  bool setVariable(uint32_t symbol, double value);
  bool setVariableValue(const char* name, int length, uint32_t symbol, const Value& value);
  void clearVariables() {
    variableCount = 0;
    functionCount = 0;
    workspace.reset();
  }
  // Resets in place; avoids materializing a temporary EvalContext on the task stack.
  void reset() {
    workspace.reset();
    functionFrames.release();
    variableCount = 0;
    functionCount = 0;
    ans = 0.0;
    ansValue = Value{};
    rngState = 0x12345678u;
    angleMode = AngleMode::Degrees;
    format = NumberFormatSettings{};
    userCallDepth = 0;
    evalDepth = 0;
  }
  UserFunction* findFunction(const char* name, int length);
  bool defineFunction(const char* name, int length, const char* params[], const int paramCount, const char* body,
                      int bodyLength);
};

struct SolveInterval {
  double lo = 0.0;
  double hi = 0.0;
  bool loClosed = true;
  bool hiClosed = true;
};

struct EngineResult {
  bool ok = false;
  StatementKind kind = StatementKind::Expression;
  double value = 0.0;
  Value resultValue;
  uint32_t assignSymbol = 0;
  char assignName[kMaxNameLength + 1] = {};
  int rootCount = 0;
  double roots[kMaxSolveRoots] = {};
  int complexRootCount = 0;
  ComplexNumber complexRoots[kMaxSolveRoots] = {};
  int rootVariableCount = 0;
  uint32_t rootVariables[kMaxSolveRoots] = {};
  char rootVariableNames[kMaxSolveRoots][kMaxNameLength + 1] = {};
  int intervalCount = 0;
  SolveInterval intervals[kMaxSolveRoots + 1] = {};
  double solveLo = -10.0;
  double solveHi = 10.0;
  // Caller-owned scratch for the linear system solver so the matrix stays off
  // the ESP32-C3 stack.
  double linearWork[kMaxLinearUnknowns][kMaxLinearUnknowns + 1] = {};
  ErrorInfo error{};
};

// Parses and evaluates one statement. The AST workspace is owned by the caller
// (Activity or test); list/matrix buffers and scratch allocate on demand.
bool evaluateStatement(const char* text, int length, EvalContext& context, Ast& ast, EngineResult& result);

// Evaluates a parsed node as a real scalar. Exposed for parser/evaluator tests.
bool evaluateNode(const Ast& ast, uint8_t nodeIndex, EvalContext& context, double& value, ErrorInfo& error);

// Typed evaluation entry point used by the engine and builtins.
bool evaluateValueNode(const Ast& ast, uint8_t nodeIndex, EvalContext& context, Value& value, ErrorInfo& error);

}  // namespace calc
