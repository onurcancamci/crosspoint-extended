#pragma once

#include <cstddef>
#include <cstdint>

namespace calc {

enum class CalcError : uint8_t {
  None = 0,
  Syntax,
  UnknownIdentifier,
  UnknownFunction,
  ArgumentCount,
  Domain,
  DivisionByZero,
  Overflow,
  UndefinedVariable,
  TooManyVariables,
  TooComplex,
  Unsupported,
  InvalidAssignment,
  RelationNotAllowed,
  InvalidVariable,
  NotLinear,
  SingularSystem,
  InvalidSystem,
};

struct ErrorInfo {
  CalcError code = CalcError::None;
  int position = -1;
};

const char* errorText(CalcError code);

// Formats a result into `out`. Returns the number of characters written
// (excluding the terminator), or 0 if the buffer is too small.
int formatNumber(double value, char* out, size_t size, int significantDigits = 12);

}  // namespace calc
