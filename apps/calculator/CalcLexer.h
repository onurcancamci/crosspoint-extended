#pragma once

#include <cstdint>

#include "CalcValue.h"

namespace calc {

enum class TokenKind : uint8_t {
  End = 0,
  Number,
  Identifier,
  Invalid,
  Plus,
  Minus,
  Star,
  Slash,
  Caret,
  Bang,
  Percent,
  LParen,
  RParen,
  Comma,
  Semicolon,
  Colon,
  LBrace,
  RBrace,
  LBracket,
  RBracket,
  Equal,
  Less,
  Greater,
  LessEqual,
  GreaterEqual,
  NotEqual,
  ShiftLeft,
  ShiftRight,
};

struct Token {
  TokenKind kind = TokenKind::End;
  int position = 0;
  double number = 0.0;
  RationalNumber rational{0, 1};
  bool exact = false;
  const char* name = nullptr;
  uint8_t nameLength = 0;
  // Non-zero for a single-letter variable (Unicode codepoint, including
  // ASCII letters and Greek letters).
  uint32_t symbol = 0;
};

class Lexer {
 public:
  Lexer(const char* text, int length) : text_(text), length_(length) {}

  Token next();
  int position() const { return pos_; }

 private:
  const char* text_;
  int length_;
  int pos_ = 0;
};

}  // namespace calc
