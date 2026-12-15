#pragma once

#include <cstdint>

#include "CalcValue.h"

namespace calc {

ComplexNumber makeComplex(double real, double imag);
ComplexNumber complexAdd(const ComplexNumber& a, const ComplexNumber& b);
ComplexNumber complexSub(const ComplexNumber& a, const ComplexNumber& b);
ComplexNumber complexMul(const ComplexNumber& a, const ComplexNumber& b);
ComplexNumber complexDiv(const ComplexNumber& a, const ComplexNumber& b, bool& divisionByZero);
ComplexNumber complexNeg(const ComplexNumber& a);
ComplexNumber complexConj(const ComplexNumber& a);
double complexAbs(const ComplexNumber& a);
double complexArg(const ComplexNumber& a);
bool complexPow(const ComplexNumber& base, const ComplexNumber& exponent, ComplexNumber& out, CalcError& error);
bool complexSqrt(const ComplexNumber& a, ComplexNumber& out);
bool complexExp(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexLn(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexLog10(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexSin(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexCos(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexTan(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexAsin(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexAcos(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexAtan(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexSinh(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexCosh(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexTanh(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexAsinh(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexAcosh(const ComplexNumber& a, ComplexNumber& out, CalcError& error);
bool complexAtanh(const ComplexNumber& a, ComplexNumber& out, CalcError& error);

}  // namespace calc
