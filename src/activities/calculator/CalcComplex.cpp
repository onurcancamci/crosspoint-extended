#include "CalcComplex.h"

#include <cmath>

namespace calc {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

bool finishComplex(const ComplexNumber& value, ComplexNumber& out, CalcError& error) {
  if (!std::isfinite(value.real) || !std::isfinite(value.imag)) {
    error = std::isnan(value.real) || std::isnan(value.imag) ? CalcError::Domain : CalcError::Overflow;
    return false;
  }
  out = value;
  error = CalcError::None;
  return true;
}

}  // namespace

ComplexNumber makeComplex(const double real, const double imag) { return ComplexNumber{real, imag}; }

ComplexNumber complexAdd(const ComplexNumber& a, const ComplexNumber& b) {
  return ComplexNumber{a.real + b.real, a.imag + b.imag};
}

ComplexNumber complexSub(const ComplexNumber& a, const ComplexNumber& b) {
  return ComplexNumber{a.real - b.real, a.imag - b.imag};
}

ComplexNumber complexMul(const ComplexNumber& a, const ComplexNumber& b) {
  return ComplexNumber{a.real * b.real - a.imag * b.imag, a.real * b.imag + a.imag * b.real};
}

ComplexNumber complexDiv(const ComplexNumber& a, const ComplexNumber& b, bool& divisionByZero) {
  const double denom = b.real * b.real + b.imag * b.imag;
  if (denom == 0.0) {
    divisionByZero = true;
    return ComplexNumber{0.0, 0.0};
  }
  divisionByZero = false;
  return ComplexNumber{(a.real * b.real + a.imag * b.imag) / denom, (a.imag * b.real - a.real * b.imag) / denom};
}

ComplexNumber complexNeg(const ComplexNumber& a) { return ComplexNumber{-a.real, -a.imag}; }

ComplexNumber complexConj(const ComplexNumber& a) { return ComplexNumber{a.real, -a.imag}; }

double complexAbs(const ComplexNumber& a) { return std::hypot(a.real, a.imag); }

double complexArg(const ComplexNumber& a) { return std::atan2(a.imag, a.real); }

bool complexPow(const ComplexNumber& base, const ComplexNumber& exponent, ComplexNumber& out, CalcError& error) {
  error = CalcError::None;
  if (base.real == 0.0 && base.imag == 0.0) {
    if (exponent.real == 0.0 && exponent.imag == 0.0) {
      out = ComplexNumber{1.0, 0.0};
      return true;
    }
    if (exponent.imag == 0.0 && exponent.real < 0.0) {
      error = CalcError::DivisionByZero;
      return false;
    }
    out = ComplexNumber{0.0, 0.0};
    return true;
  }
  if (exponent.real == 0.0 && exponent.imag == 0.0) {
    out = ComplexNumber{1.0, 0.0};
    return true;
  }
  const double magnitude = complexAbs(base);
  const double angle = complexArg(base);
  const double lnR = std::log(magnitude);
  const double realPart = exponent.real * lnR - exponent.imag * angle;
  const double imagPart = exponent.real * angle + exponent.imag * lnR;
  if (realPart > 709.782712893384) {
    error = CalcError::Overflow;
    return false;
  }
  const double expReal = std::exp(realPart);
  const ComplexNumber result{expReal * std::cos(imagPart), expReal * std::sin(imagPart)};
  if (std::isnan(result.real) || std::isnan(result.imag)) {
    error = CalcError::Domain;
    return false;
  }
  if (!std::isfinite(result.real) || !std::isfinite(result.imag)) {
    error = CalcError::Overflow;
    return false;
  }
  out = result;
  return true;
}

bool complexSqrt(const ComplexNumber& a, ComplexNumber& out) {
  if (a.imag == 0.0 && a.real >= 0.0) {
    out = ComplexNumber{std::sqrt(a.real), 0.0};
    return true;
  }
  const double magnitude = complexAbs(a);
  const double real = std::sqrt((magnitude + a.real) * 0.5);
  const double imag = std::sqrt((magnitude - a.real) * 0.5) * (a.imag < 0.0 ? -1.0 : 1.0);
  out = ComplexNumber{real, imag};
  return true;
}

bool complexExp(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  if (a.real > 709.782712893384) {
    error = CalcError::Overflow;
    return false;
  }
  const double expReal = std::exp(a.real);
  return finishComplex(ComplexNumber{expReal * std::cos(a.imag), expReal * std::sin(a.imag)}, out, error);
}

bool complexLn(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  const double magnitude = complexAbs(a);
  if (magnitude == 0.0) {
    error = CalcError::Domain;
    return false;
  }
  return finishComplex(ComplexNumber{std::log(magnitude), complexArg(a)}, out, error);
}

bool complexLog10(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  ComplexNumber natural;
  if (!complexLn(a, natural, error)) return false;
  const double inv = 1.0 / std::log(10.0);
  return finishComplex(ComplexNumber{natural.real * inv, natural.imag * inv}, out, error);
}

bool complexSin(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  return finishComplex(ComplexNumber{std::sin(a.real) * std::cosh(a.imag), std::cos(a.real) * std::sinh(a.imag)}, out,
                       error);
}

bool complexCos(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  return finishComplex(ComplexNumber{std::cos(a.real) * std::cosh(a.imag), -std::sin(a.real) * std::sinh(a.imag)}, out,
                       error);
}

bool complexTan(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  ComplexNumber sine;
  ComplexNumber cosine;
  if (!complexSin(a, sine, error) || !complexCos(a, cosine, error)) return false;
  bool divisionByZero = false;
  const ComplexNumber result = complexDiv(sine, cosine, divisionByZero);
  if (divisionByZero) {
    error = CalcError::Domain;
    return false;
  }
  return finishComplex(result, out, error);
}

bool complexAsin(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  // -i * ln(i*a + sqrt(1 - a^2))
  const ComplexNumber oneMinusA2 = complexSub(ComplexNumber{1.0, 0.0}, complexMul(a, a));
  ComplexNumber root;
  complexSqrt(oneMinusA2, root);
  const ComplexNumber inside = complexAdd(ComplexNumber{-a.imag, a.real}, root);
  if (inside.real == 0.0 && inside.imag == 0.0) {
    out = ComplexNumber{0.0, 0.0};
    error = CalcError::None;
    return true;
  }
  ComplexNumber logValue;
  if (!complexLn(inside, logValue, error)) return false;
  const ComplexNumber result{logValue.imag, -logValue.real};
  return finishComplex(result, out, error);
}

bool complexAcos(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  ComplexNumber asinValue;
  if (!complexAsin(a, asinValue, error)) return false;
  return finishComplex(ComplexNumber{kPi * 0.5 - asinValue.real, -asinValue.imag}, out, error);
}

bool complexAtan(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  // (1/2i) * (ln(1 + i a) - ln(1 - i a))
  const ComplexNumber ia{-a.imag, a.real};
  ComplexNumber plus;
  ComplexNumber minus;
  if (!complexLn(complexAdd(ComplexNumber{1.0, 0.0}, ia), plus, error) ||
      !complexLn(complexSub(ComplexNumber{1.0, 0.0}, ia), minus, error)) {
    return false;
  }
  const ComplexNumber diff = complexSub(plus, minus);
  // Divide by 2i => (imag/2, -real/2)
  return finishComplex(ComplexNumber{diff.imag * 0.5, -diff.real * 0.5}, out, error);
}

bool complexSinh(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  return finishComplex(ComplexNumber{std::sinh(a.real) * std::cos(a.imag), std::cosh(a.real) * std::sin(a.imag)}, out,
                       error);
}

bool complexCosh(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  return finishComplex(ComplexNumber{std::cosh(a.real) * std::cos(a.imag), std::sinh(a.real) * std::sin(a.imag)}, out,
                       error);
}

bool complexTanh(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  ComplexNumber sinhValue;
  ComplexNumber coshValue;
  if (!complexSinh(a, sinhValue, error) || !complexCosh(a, coshValue, error)) return false;
  bool divisionByZero = false;
  const ComplexNumber result = complexDiv(sinhValue, coshValue, divisionByZero);
  if (divisionByZero) {
    error = CalcError::Domain;
    return false;
  }
  return finishComplex(result, out, error);
}

bool complexAsinh(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  const ComplexNumber a2 = complexAdd(complexMul(a, a), ComplexNumber{1.0, 0.0});
  ComplexNumber root;
  complexSqrt(a2, root);
  return complexLn(complexAdd(a, root), out, error);
}

bool complexAcosh(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  const ComplexNumber a2minus1 = complexSub(complexMul(a, a), ComplexNumber{1.0, 0.0});
  ComplexNumber root;
  complexSqrt(a2minus1, root);
  return complexLn(complexAdd(a, root), out, error);
}

bool complexAtanh(const ComplexNumber& a, ComplexNumber& out, CalcError& error) {
  const ComplexNumber one{1.0, 0.0};
  const ComplexNumber numerator = complexAdd(one, a);
  const ComplexNumber denominator = complexSub(one, a);
  if (denominator.real == 0.0 && denominator.imag == 0.0) {
    error = CalcError::DivisionByZero;
    return false;
  }
  ComplexNumber logNumerator;
  ComplexNumber logDenominator;
  if (!complexLn(numerator, logNumerator, error) || !complexLn(denominator, logDenominator, error)) return false;
  const ComplexNumber diff = complexSub(logNumerator, logDenominator);
  return finishComplex(ComplexNumber{diff.real * 0.5, diff.imag * 0.5}, out, error);
}

}  // namespace calc
