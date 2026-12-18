#include "CalcRational.h"

#include <cmath>
#include <cstdlib>
#include <limits>

namespace calc {
namespace {

int64_t absChecked(const int64_t value, bool& ok) {
  if (value == std::numeric_limits<int64_t>::min()) {
    ok = false;
    return 0;
  }
  ok = true;
  return value < 0 ? -value : value;
}

bool addInt64(const int64_t a, const int64_t b, int64_t& out) {
  if (b > 0 && a > std::numeric_limits<int64_t>::max() - b) return false;
  if (b < 0 && a < std::numeric_limits<int64_t>::min() - b) return false;
  out = a + b;
  return true;
}

bool subInt64(const int64_t a, const int64_t b, int64_t& out) {
  if (b < 0 && a > std::numeric_limits<int64_t>::max() + b) return false;
  if (b > 0 && a < std::numeric_limits<int64_t>::min() + b) return false;
  out = a - b;
  return true;
}

bool mulInt64(const int64_t a, const int64_t b, int64_t& out) {
  if (a == 0 || b == 0) {
    out = 0;
    return true;
  }
  bool ok = false;
  const int64_t aa = absChecked(a, ok);
  if (!ok) return false;
  const int64_t bb = absChecked(b, ok);
  if (!ok) return false;
  const int64_t limit = std::numeric_limits<int64_t>::max();
  if (aa > limit / bb) return false;
  const int64_t product = aa * bb;
  if ((a < 0) == (b < 0)) {
    out = product;
  } else {
    out = -product;
  }
  return true;
}

int64_t gcd64(const int64_t a, const int64_t b) {
  bool ok = false;
  int64_t x = absChecked(a, ok);
  if (!ok) return 0;
  int64_t y = absChecked(b, ok);
  if (!ok) return 0;
  while (y != 0) {
    const int64_t t = x % y;
    x = y;
    y = t;
  }
  return x;
}

bool normalizeChecked(int64_t numerator, int64_t denominator, RationalNumber& out) {
  bool overflow = false;
  out = normalizeRational(numerator, denominator, overflow);
  return !overflow;
}

}  // namespace

bool rationalIsValid(const RationalNumber& value) { return value.denominator != 0; }

bool rationalFromInt(const int64_t value, RationalNumber& out) {
  out = RationalNumber{value, 1};
  return true;
}

bool rationalNegate(const RationalNumber& value, RationalNumber& out) {
  if (!rationalIsValid(value) || value.numerator == std::numeric_limits<int64_t>::min()) return false;
  out = RationalNumber{-value.numerator, value.denominator};
  return true;
}

bool rationalAdd(const RationalNumber& left, const RationalNumber& right, RationalNumber& out) {
  if (!rationalIsValid(left) || !rationalIsValid(right)) return false;
  const int64_t g = gcd64(left.denominator, right.denominator);
  if (g == 0) return false;
  const int64_t leftScale = right.denominator / g;
  const int64_t rightScale = left.denominator / g;
  int64_t a = 0;
  int64_t b = 0;
  int64_t sum = 0;
  if (!mulInt64(left.numerator, leftScale, a) || !mulInt64(right.numerator, rightScale, b) || !addInt64(a, b, sum)) {
    return false;
  }
  const int64_t denom = left.denominator * leftScale;
  return normalizeChecked(sum, denom, out);
}

bool rationalSub(const RationalNumber& left, const RationalNumber& right, RationalNumber& out) {
  RationalNumber negated;
  if (!rationalNegate(right, negated)) return false;
  return rationalAdd(left, negated, out);
}

bool rationalMul(const RationalNumber& left, const RationalNumber& right, RationalNumber& out) {
  if (!rationalIsValid(left) || !rationalIsValid(right)) return false;
  if (left.numerator == 0 || right.numerator == 0) {
    out = RationalNumber{0, 1};
    return true;
  }
  const int64_t g1 = gcd64(left.numerator, right.denominator);
  const int64_t g2 = gcd64(right.numerator, left.denominator);
  if (g1 == 0 || g2 == 0) return false;
  bool ok = false;
  int64_t a = left.numerator / g1;
  int64_t b = right.numerator / g2;
  int64_t c = left.denominator / g2;
  int64_t d = right.denominator / g1;
  ok = true;
  int64_t numerator = 0;
  int64_t denominator = 0;
  if (!mulInt64(a, b, numerator) || !mulInt64(c, d, denominator)) return false;
  return normalizeChecked(numerator, denominator, out);
}

bool rationalDiv(const RationalNumber& left, const RationalNumber& right, RationalNumber& out) {
  if (!rationalIsValid(left) || !rationalIsValid(right) || right.numerator == 0) return false;
  RationalNumber reciprocal{right.denominator, right.numerator};
  bool overflow = false;
  reciprocal = normalizeRational(reciprocal.numerator, reciprocal.denominator, overflow);
  if (overflow) return false;
  return rationalMul(left, reciprocal, out);
}

bool rationalPow(const RationalNumber& base, const int64_t exponent, RationalNumber& out, CalcError& error) {
  error = CalcError::None;
  if (!rationalIsValid(base)) {
    error = CalcError::Domain;
    return false;
  }
  if (exponent == 0) {
    out = RationalNumber{1, 1};
    return true;
  }
  if (exponent < 0 && base.numerator == 0) {
    error = CalcError::DivisionByZero;
    return false;
  }
  uint64_t remaining = exponent < 0 ? static_cast<uint64_t>(-(exponent + 1)) + 1u : static_cast<uint64_t>(exponent);
  RationalNumber result{1, 1};
  RationalNumber factor = exponent < 0 ? RationalNumber{base.denominator, base.numerator} : base;
  while (remaining > 0) {
    if ((remaining & 1u) != 0) {
      if (!rationalMul(result, factor, result)) {
        error = CalcError::Overflow;
        return false;
      }
    }
    remaining >>= 1u;
    if (remaining > 0 && !rationalMul(factor, factor, factor)) {
      error = CalcError::Overflow;
      return false;
    }
  }
  out = result;
  return true;
}

bool rationalFromDouble(const double value, RationalNumber& out) {
  if (!std::isfinite(value)) return false;
  if (std::fabs(value) > 9007199254740992.0) return false;
  int exponent = 0;
  const double mantissa = std::frexp(value, &exponent);
  int64_t scaled = static_cast<int64_t>(std::llround(std::ldexp(mantissa, 53)));
  int shift = exponent - 53;
  int64_t numerator = scaled;
  int64_t denominator = 1;
  while (shift > 0) {
    if (numerator > std::numeric_limits<int64_t>::max() / 2) return false;
    numerator *= 2;
    --shift;
  }
  while (shift < 0) {
    if (denominator > std::numeric_limits<int64_t>::max() / 2) return false;
    denominator *= 2;
    ++shift;
  }
  return normalizeChecked(numerator, denominator, out);
}

double rationalToDouble(const RationalNumber& value) {
  if (!rationalIsValid(value)) return 0.0;
  return static_cast<double>(value.numerator) / static_cast<double>(value.denominator);
}

int compareRational(const RationalNumber& left, const RationalNumber& right) {
  // Compare without overflowing products using long double when available.
  const long double lhs = static_cast<long double>(left.numerator) * static_cast<long double>(right.denominator);
  const long double rhs = static_cast<long double>(right.numerator) * static_cast<long double>(left.denominator);
  if (lhs < rhs) return -1;
  if (lhs > rhs) return 1;
  return 0;
}

bool rationalIsInteger(const RationalNumber& value) { return rationalIsValid(value) && value.denominator == 1; }

}  // namespace calc
