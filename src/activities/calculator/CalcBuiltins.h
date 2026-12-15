#pragma once

#include <cstdint>

#include "CalcValue.h"

namespace calc {

enum class AngleMode : uint8_t { Degrees = 0, Radians = 1, Gradians = 2 };

constexpr int kMaxLinearUnknowns = 10;
// Call frames are sized for the widest call (solve system arguments).
constexpr int kMaxCallArgs = kMaxLinearUnknowns;

enum class FunctionId : uint8_t {
  Abs = 0,
  Sign,
  Min,
  Max,
  Floor,
  Ceil,
  Round,
  Sqrt,
  Cbrt,
  Root,
  Exp,
  Ln,
  Log10,
  Log2,
  LogB,
  Mod,
  Gcd,
  Lcm,
  NCr,
  NPr,
  Hypot,
  Rand,
  Randint,
  Dms,
  ToDeg,
  ToRad,
  Rad,
  Deg,
  Sin,
  Cos,
  Tan,
  Asin,
  Acos,
  Atan,
  Atan2,
  Sec,
  Csc,
  Cot,
  Sinh,
  Cosh,
  Tanh,
  Sech,
  Csch,
  Coth,
  Asinh,
  Acosh,
  Atanh,
  Asech,
  Acsch,
  Acoth,
  Solve,
  // Complex helpers.
  Re,
  Im,
  Conj,
  Arg,
  Polar,
  // Numeric calculus and calculus helpers.
  Deriv,
  NDeriv,
  Integral,
  Limit,
  Sum,
  Prod,
  // Lists, statistics and finance.
  Mean,
  Median,
  Mode,
  Stdev,
  StdevP,
  Variance,
  VarianceP,
  Sort,
  LinReg,
  QuadReg,
  ExpReg,
  LogReg,
  Correlation,
  Covariance,
  NormalPdf,
  NormalCdf,
  InvNorm,
  BinomPdf,
  BinomCdf,
  Pv,
  Fv,
  Pmt,
  Nper,
  Rate,
  Npv,
  Irr,
  PoissonPdf,
  PoissonCdf,
  GeomPdf,
  GeomCdf,
  Amort,
  AmortRow,
  // Matrices and linear algebra.
  Det,
  Inv,
  Transpose,
  Trace,
  Rank,
  Rref,
  Identity,
  Dim,
  Rows,
  Cols,
  Dot,
  Cross,
  Norm,
  // Units and conversions.
  Convert,
  // Programmer / bitwise and number theory.
  And,
  Or,
  Xor,
  Not,
  Shl,
  Shr,
  RotL,
  RotR,
  Hex,
  Bin,
  Oct,
  Dec,
  IsPrime,
  PrimeFactors,
  Divisors,
  Totient,
  PrimePi,
  NextPrime,
  PrevPrime,
  ModInv,
  ModPow,
  Fib,
  Lucas,
  Gamma,
  LGamma,
  Erf,
  Erfc,
  Beta,
  // Symbolic CAS operations.
  Simplify,
  Expand,
  Factor,
  Diff,
  Integrate,
  Count
};

enum class ConstantId : uint8_t { Pi = 0, E, Tau, Inf, Ans, ImaginaryUnit, True, False, Count };

struct FunctionInfo {
  const char* name;
  FunctionId id;
  uint8_t minArgs;
  uint8_t maxArgs;
};

const FunctionInfo* functionInfo(FunctionId id);
bool findFunction(const char* name, int length, FunctionId& id);
bool findConstant(const char* name, int length, ConstantId& id);
bool matchReservedIdentifier(const char* text, int remaining, int& matchedLength);

bool applyFactorial(double value, double& result, CalcError& error);
bool applyPercent(double value, double& result, CalcError& error);

// `args` is an array of `argc` doubles. Returns false and sets `error` on a
// domain/overflow/argument-count failure.
bool callBuiltin(FunctionId id, const double* args, int argc, AngleMode angleMode, uint32_t& rngState, double& result,
                 CalcError& error);

}  // namespace calc
