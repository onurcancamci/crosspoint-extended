#include "CalcValue.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace calc {

const char* errorText(const CalcError code) {
  switch (code) {
    case CalcError::None:
      return "";
    case CalcError::Syntax:
      return "SYNTAX";
    case CalcError::UnknownIdentifier:
      return "UNKNOWN IDENTIFIER";
    case CalcError::UnknownFunction:
      return "UNKNOWN FUNCTION";
    case CalcError::ArgumentCount:
      return "ARGUMENT COUNT";
    case CalcError::Domain:
      return "DOMAIN ERROR";
    case CalcError::DivisionByZero:
      return "DIV BY ZERO";
    case CalcError::Overflow:
      return "OVERFLOW";
    case CalcError::UndefinedVariable:
      return "UNDEFINED VARIABLE";
    case CalcError::TooManyVariables:
      return "TOO MANY VARIABLES";
    case CalcError::TooComplex:
      return "TOO COMPLEX";
    case CalcError::Unsupported:
      return "UNSUPPORTED";
    case CalcError::InvalidAssignment:
      return "INVALID ASSIGNMENT";
    case CalcError::RelationNotAllowed:
      return "RELATION NOT ALLOWED";
    case CalcError::InvalidVariable:
      return "INVALID VARIABLE";
    case CalcError::NotLinear:
      return "SYSTEM NOT LINEAR";
    case CalcError::SingularSystem:
      return "NO UNIQUE SOLUTION";
    case CalcError::InvalidSystem:
      return "INVALID SYSTEM";
  }
  return "ERROR";
}

int formatNumber(double value, char* out, const size_t size, const int significantDigits) {
  if (out == nullptr || size == 0) return 0;
  out[0] = '\0';
  if (std::isnan(value)) {
    const char text[] = "NaN";
    if (size <= sizeof(text) - 1) return 0;
    std::memcpy(out, text, sizeof(text));
    return static_cast<int>(sizeof(text) - 1);
  }
  if (std::isinf(value)) {
    // UTF-8 infinity sign.
    const char* text = value < 0 ? "-\xE2\x88\x9E" : "\xE2\x88\x9E";
    const size_t length = std::strlen(text);
    if (size <= length) return 0;
    std::memcpy(out, text, length + 1);
    return static_cast<int>(length);
  }
  if (value == 0.0) value = 0.0;  // collapse -0

  int digits = significantDigits;
  if (digits < 1) digits = 1;
  if (digits > 17) digits = 17;
  const int written = std::snprintf(out, size, "%.*g", digits, value);
  if (written <= 0 || static_cast<size_t>(written) >= size) {
    out[0] = '\0';
    return 0;
  }
  if (std::strcmp(out, "-0") == 0) {
    out[0] = '0';
    out[1] = '\0';
    return 1;
  }
  return written;
}

}  // namespace calc
