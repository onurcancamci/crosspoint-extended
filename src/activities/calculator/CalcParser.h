#pragma once

#include <cstdint>

#include "CalcBuiltins.h"
#include "CalcValue.h"

namespace calc {

// Node links are uint8_t with kNoNode as sentinel, so the node cap stays below 255.
constexpr int kMaxAstNodes = 240;
constexpr int kMaxParseDepth = 32;
constexpr int kMaxAstNameBytes = 512;
constexpr int kMaxNameLength = 31;
constexpr uint8_t kNoNode = 255;

enum class NodeKind : uint8_t {
  Number = 0,
  Variable,
  Constant,
  Unary,
  Binary,
  Call,
  Relation,
  List,
  Matrix,
  UserCall,
  Convert,
  Index,
  Slice,
};

enum class UnaryOp : uint8_t { Negate = 1, Factorial, Percent, Not };

enum class BinaryOp : uint8_t {
  Add = 1,
  Subtract,
  Multiply,
  Divide,
  Power,
  LogicalAnd,
  LogicalOr,
  LogicalXor,
  ShiftLeft,
  ShiftRight,
};

enum class RelationOp : uint8_t {
  Equal = 1,
  Less,
  Greater,
  LessEqual,
  GreaterEqual,
  NotEqual,
};

union NodeData {
  double number;
  RationalNumber rational;
  NodeData() : number(0.0) {}
};

constexpr uint8_t kNodeExact = 0x01;

struct Node {
  NodeKind kind = NodeKind::Number;
  uint8_t op = 0;
  uint8_t a = kNoNode;
  uint8_t b = kNoNode;
  uint8_t next = kNoNode;
  int16_t position = 0;
  uint16_t nameOffset = 0;
  uint8_t nameLength = 0;
  uint8_t flags = 0;
  uint32_t symbol = 0;
  NodeData data;
};

struct Ast {
  Node nodes[kMaxAstNodes];
  char names[kMaxAstNameBytes];
  uint16_t count = 0;
  uint16_t nameUsed = 0;
  uint8_t root = kNoNode;
};

enum class StatementKind : uint8_t { Expression = 0, Assignment, FunctionDefinition, Solve };

struct ParsedStatement {
  StatementKind kind = StatementKind::Expression;
  uint8_t root = kNoNode;
  uint32_t assignSymbol = 0;
  uint16_t assignNameOffset = 0;
  uint8_t assignNameLength = 0;
  uint8_t functionNode = kNoNode;
  int16_t assignPosition = 0;
  int16_t bodyStart = 0;
  int16_t bodyLength = 0;
  bool ok = false;
  ErrorInfo error{};
};

// Parses one complete statement: expression, assignment, function definition,
// or solve(...).
bool parseStatement(const char* text, int length, Ast& ast, ParsedStatement& out);

// Helpers for reading identifier names stored in an Ast.
const char* astName(const Ast& ast, uint16_t offset, uint8_t length);

}  // namespace calc
