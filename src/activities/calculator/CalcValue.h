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
  DimensionMismatch,
  UnitMismatch,
  NotInvertible,
  NotConverged,
  InvalidArgument,
  LimitDoesNotExist,
};

struct ErrorInfo {
  CalcError code = CalcError::None;
  int position = -1;
};

const char* errorText(CalcError code);

enum class NumberFormatMode : uint8_t { Auto = 0, Fixed, Scientific, Engineering, Decimal, Fraction };

enum class NumberBase : uint8_t { Dec = 0, Hex, Bin, Oct };

struct NumberFormatSettings {
  NumberFormatMode mode = NumberFormatMode::Auto;
  uint8_t significantDigits = 12;
  uint8_t decimalPlaces = 4;
  NumberBase base = NumberBase::Dec;
  uint8_t bitWidth = 32;
  bool complexPolar = false;
};

enum class ValueKind : uint8_t {
  Invalid = 0,
  Real,
  Rational,
  Complex,
  Bool,
  List,
  Matrix,
  Unit,
  Symbolic,
  Text,
};

struct RationalNumber {
  int64_t numerator;
  int64_t denominator;
};

struct ComplexNumber {
  double real;
  double imag;
};

constexpr int kUnitDimensionCount = 7;
constexpr int kMaxUnitSlots = 12;
constexpr int kMaxTextSlots = 4;
constexpr int kMaxTextLength = 48;

struct UnitQuantity {
  double siValue = 0.0;
  double displayScale = 1.0;
  int8_t dims[kUnitDimensionCount] = {};
  uint16_t numUnit = 0;  // 1-based unit table id, 0 = none/base dims
  uint16_t denUnit = 0;
};

union ValuePayload {
  double real;
  RationalNumber rational;
  ComplexNumber complex;
  bool boolean;
  uint16_t handle;  // arena slot for List/Matrix/Unit/Symbolic
};

struct Value {
  ValueKind kind;
  ValuePayload payload;

  Value() : kind(ValueKind::Invalid), payload{} {}

  static Value real(double v) {
    Value out;
    out.kind = ValueKind::Real;
    out.payload.real = v;
    return out;
  }
  static Value rational(RationalNumber v) {
    Value out;
    out.kind = ValueKind::Rational;
    out.payload.rational = v;
    return out;
  }
  static Value complex(ComplexNumber v) {
    Value out;
    out.kind = ValueKind::Complex;
    out.payload.complex = v;
    return out;
  }
  static Value boolean(bool v) {
    Value out;
    out.kind = ValueKind::Bool;
    out.payload.boolean = v;
    return out;
  }
  static Value handle(ValueKind handleKind, uint16_t slot) {
    Value out;
    out.kind = handleKind;
    out.payload.handle = slot;
    return out;
  }
};

// Normalizes a rational and reports overflow/non-finite denominator conditions.
RationalNumber normalizeRational(int64_t numerator, int64_t denominator, bool& overflow);

// Formats a result into `out`. Returns the number of characters written
// (excluding the terminator), or 0 if the buffer is too small.
int formatNumber(double value, char* out, size_t size, int significantDigits = 12);
int formatNumber(double value, char* out, size_t size, const NumberFormatSettings& settings);
int formatRational(const RationalNumber& value, char* out, size_t size, const NumberFormatSettings& settings);
int formatComplex(const ComplexNumber& value, char* out, size_t size, const NumberFormatSettings& settings);
int formatIntegerBase(int64_t value, NumberBase base, uint8_t bitWidth, char* out, size_t size);

}  // namespace calc
