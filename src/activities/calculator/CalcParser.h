#pragma once

#include <cstdint>

#include "CalcBuiltins.h"
#include "CalcValue.h"

namespace calc {

constexpr int kMaxAstNodes = 128;
constexpr int kMaxParseDepth = 32;
constexpr uint8_t kNoNode = 255;

enum class NodeKind : uint8_t {
  Number = 0,
  Variable,
  Constant,
  Unary,
  Binary,
  Call,
  Relation,
};

enum class UnaryOp : uint8_t { Negate = 1, Factorial, Percent };

enum class BinaryOp : uint8_t { Add = 1, Subtract, Multiply, Divide, Power };

enum class RelationOp : uint8_t {
  Equal = 1,
  Less,
  Greater,
  LessEqual,
  GreaterEqual,
  NotEqual,
};

struct Node {
  NodeKind kind = NodeKind::Number;
  uint8_t op = 0;
  uint8_t a = kNoNode;
  uint8_t b = kNoNode;
  uint8_t next = kNoNode;
  int16_t position = 0;
  uint32_t symbol = 0;
  double number = 0.0;
};

struct Ast {
  Node nodes[kMaxAstNodes];
  uint16_t count = 0;
  uint8_t root = kNoNode;
};

enum class StatementKind : uint8_t { Expression = 0, Assignment, Solve };

struct ParsedStatement {
  StatementKind kind = StatementKind::Expression;
  uint8_t root = kNoNode;
  uint32_t assignSymbol = 0;
  int16_t assignPosition = 0;
  bool ok = false;
  ErrorInfo error{};
};

// Parses one complete statement: expression, assignment, or solve(...).
bool parseStatement(const char* text, int length, Ast& ast, ParsedStatement& out);

}  // namespace calc
