#include "CalcValue.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace calc {

RationalNumber normalizeRational(int64_t numerator, int64_t denominator, bool& overflow) {
  overflow = false;
  if (denominator == 0 || numerator == INT64_MIN || denominator == INT64_MIN) {
    overflow = true;
    return RationalNumber{0, 1};
  }
  if (denominator < 0) {
    numerator = -numerator;
    denominator = -denominator;
  }
  int64_t a = numerator < 0 ? -numerator : numerator;
  int64_t b = denominator;
  while (b != 0) {
    const int64_t t = a % b;
    a = b;
    b = t;
  }
  const int64_t gcd = a == 0 ? 1 : a;
  return RationalNumber{numerator / gcd, denominator / gcd};
}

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
  NumberFormatSettings settings;
  settings.significantDigits = static_cast<uint8_t>(significantDigits);
  return formatNumber(value, out, size, settings);
}

int formatNumber(double value, char* out, const size_t size, const NumberFormatSettings& settings) {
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

  int digits = settings.significantDigits;
  if (digits < 1) digits = 1;
  if (digits > 17) digits = 17;

  int written = 0;
  switch (settings.mode) {
    case NumberFormatMode::Auto:
      written = std::snprintf(out, size, "%.*g", digits, value);
      break;
    case NumberFormatMode::Fixed: {
      int places = settings.decimalPlaces;
      if (places < 0) places = 0;
      if (places > 9) places = 9;
      written = std::snprintf(out, size, "%.*f", places, value);
      break;
    }
    case NumberFormatMode::Scientific:
      written = std::snprintf(out, size, "%.*e", digits - 1, value);
      break;
    case NumberFormatMode::Engineering: {
      const double magnitude = std::fabs(value);
      int exponent = 0;
      if (magnitude > 0.0) exponent = static_cast<int>(std::floor(std::log10(magnitude)));
      int engineeringExponent = static_cast<int>(std::floor(static_cast<double>(exponent) / 3.0)) * 3;
      double mantissa = value / std::pow(10.0, static_cast<double>(engineeringExponent));
      const double absMantissa = std::fabs(mantissa);
      const int integerDigits = absMantissa >= 100.0 ? 3 : (absMantissa >= 10.0 ? 2 : 1);
      int places = digits - integerDigits;
      if (places < 0) places = 0;
      char mantissaText[32];
      for (int attempt = 0; attempt < 2; ++attempt) {
        const int n = std::snprintf(mantissaText, sizeof(mantissaText), "%.*f", places, mantissa);
        if (n <= 0 || static_cast<size_t>(n) >= sizeof(mantissaText)) break;
        double check = 0.0;
        if (std::sscanf(mantissaText, "%lf", &check) == 1 && std::fabs(check) >= 1000.0) {
          mantissa /= 1000.0;
          engineeringExponent += 3;
          continue;
        }
        break;
      }
      written = std::snprintf(out, size, "%se%+03d", mantissaText, engineeringExponent);
      break;
    }
  }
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
