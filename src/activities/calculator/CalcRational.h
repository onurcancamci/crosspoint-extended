#pragma once

#include <cstdint>

#include "CalcValue.h"

namespace calc {

// Exact arithmetic on normalized signed 64-bit rationals. Every operation
// reports overflow instead of wrapping; callers fall back to double.
bool rationalIsValid(const RationalNumber& value);
bool rationalFromInt(int64_t value, RationalNumber& out);
bool rationalNegate(const RationalNumber& value, RationalNumber& out);
bool rationalAdd(const RationalNumber& left, const RationalNumber& right, RationalNumber& out);
bool rationalSub(const RationalNumber& left, const RationalNumber& right, RationalNumber& out);
bool rationalMul(const RationalNumber& left, const RationalNumber& right, RationalNumber& out);
bool rationalDiv(const RationalNumber& left, const RationalNumber& right, RationalNumber& out);
bool rationalPow(const RationalNumber& base, int64_t exponent, RationalNumber& out, CalcError& error);
bool rationalFromDouble(double value, RationalNumber& out);
double rationalToDouble(const RationalNumber& value);
int compareRational(const RationalNumber& left, const RationalNumber& right);
bool rationalIsInteger(const RationalNumber& value);

}  // namespace calc
