#include "CalcBuiltins.h"

#include <cmath>
#include <cstring>
#include <limits>

namespace calc {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMaxSafeInteger = 9007199254740992.0;  // 2^53
constexpr int kMaxArgs = 8;

constexpr FunctionInfo kFunctions[] = {
    {"abs", FunctionId::Abs, 1, 1},
    {"sign", FunctionId::Sign, 1, 1},
    {"min", FunctionId::Min, 1, kMaxArgs},
    {"max", FunctionId::Max, 1, kMaxArgs},
    {"floor", FunctionId::Floor, 1, 1},
    {"ceil", FunctionId::Ceil, 1, 1},
    {"round", FunctionId::Round, 1, 1},
    {"sqrt", FunctionId::Sqrt, 1, 1},
    {"cbrt", FunctionId::Cbrt, 1, 1},
    {"root", FunctionId::Root, 2, 2},
    {"exp", FunctionId::Exp, 1, 1},
    {"ln", FunctionId::Ln, 1, 1},
    {"log", FunctionId::Log10, 1, 1},
    {"log2", FunctionId::Log2, 1, 1},
    {"logb", FunctionId::LogB, 2, 2},
    {"mod", FunctionId::Mod, 2, 2},
    {"gcd", FunctionId::Gcd, 2, kMaxArgs},
    {"lcm", FunctionId::Lcm, 2, kMaxArgs},
    {"nCr", FunctionId::NCr, 2, 2},
    {"nPr", FunctionId::NPr, 2, 2},
    {"hypot", FunctionId::Hypot, 2, 2},
    {"rand", FunctionId::Rand, 0, 0},
    {"randint", FunctionId::Randint, 2, 2},
    {"dms", FunctionId::Dms, 1, 1},
    {"toDeg", FunctionId::ToDeg, 1, 1},
    {"toRad", FunctionId::ToRad, 1, 1},
    {"rad", FunctionId::Rad, 1, 1},
    {"deg", FunctionId::Deg, 1, 1},
    {"sin", FunctionId::Sin, 1, 1},
    {"cos", FunctionId::Cos, 1, 1},
    {"tan", FunctionId::Tan, 1, 1},
    {"asin", FunctionId::Asin, 1, 1},
    {"acos", FunctionId::Acos, 1, 1},
    {"atan", FunctionId::Atan, 1, 1},
    {"atan2", FunctionId::Atan2, 2, 2},
    {"sec", FunctionId::Sec, 1, 1},
    {"csc", FunctionId::Csc, 1, 1},
    {"cot", FunctionId::Cot, 1, 1},
    {"sinh", FunctionId::Sinh, 1, 1},
    {"cosh", FunctionId::Cosh, 1, 1},
    {"tanh", FunctionId::Tanh, 1, 1},
    {"sech", FunctionId::Sech, 1, 1},
    {"csch", FunctionId::Csch, 1, 1},
    {"coth", FunctionId::Coth, 1, 1},
    {"asinh", FunctionId::Asinh, 1, 1},
    {"acosh", FunctionId::Acosh, 1, 1},
    {"atanh", FunctionId::Atanh, 1, 1},
    {"asech", FunctionId::Asech, 1, 1},
    {"acsch", FunctionId::Acsch, 1, 1},
    {"acoth", FunctionId::Acoth, 1, 1},
    {"solve", FunctionId::Solve, 1, kMaxLinearUnknowns},
    {"re", FunctionId::Re, 1, 1},
    {"im", FunctionId::Im, 1, 1},
    {"conj", FunctionId::Conj, 1, 1},
    {"arg", FunctionId::Arg, 1, 1},
    {"polar", FunctionId::Polar, 1, 1},
    {"deriv", FunctionId::Deriv, 3, 3},
    {"nderiv", FunctionId::NDeriv, 3, 3},
    {"integral", FunctionId::Integral, 4, 4},
    {"limit", FunctionId::Limit, 3, 4},
    {"sum", FunctionId::Sum, 1, 4},
    {"prod", FunctionId::Prod, 1, 4},
    {"mean", FunctionId::Mean, 1, kMaxArgs},
    {"median", FunctionId::Median, 1, kMaxArgs},
    {"mode", FunctionId::Mode, 1, kMaxArgs},
    {"stdev", FunctionId::Stdev, 1, kMaxArgs},
    {"stdevp", FunctionId::StdevP, 1, kMaxArgs},
    {"variance", FunctionId::Variance, 1, kMaxArgs},
    {"varp", FunctionId::VarianceP, 1, kMaxArgs},
    {"sort", FunctionId::Sort, 1, kMaxArgs},
    {"linreg", FunctionId::LinReg, 2, 2},
    {"quadreg", FunctionId::QuadReg, 2, 2},
    {"expreg", FunctionId::ExpReg, 2, 2},
    {"logreg", FunctionId::LogReg, 2, 2},
    {"corr", FunctionId::Correlation, 2, 2},
    {"covar", FunctionId::Covariance, 2, 2},
    {"normalpdf", FunctionId::NormalPdf, 1, 3},
    {"normalcdf", FunctionId::NormalCdf, 1, 4},
    {"invnorm", FunctionId::InvNorm, 1, 3},
    {"binompdf", FunctionId::BinomPdf, 3, 3},
    {"binomcdf", FunctionId::BinomCdf, 3, 3},
    {"pv", FunctionId::Pv, 3, 5},
    {"fv", FunctionId::Fv, 3, 5},
    {"pmt", FunctionId::Pmt, 3, 5},
    {"nper", FunctionId::Nper, 3, 5},
    {"rate", FunctionId::Rate, 3, 6},
    {"npv", FunctionId::Npv, 2, kMaxArgs},
    {"irr", FunctionId::Irr, 1, 2},
    {"poissonpdf", FunctionId::PoissonPdf, 2, 2},
    {"poissoncdf", FunctionId::PoissonCdf, 2, 2},
    {"geompdf", FunctionId::GeomPdf, 2, 2},
    {"geomcdf", FunctionId::GeomCdf, 2, 2},
    {"amort", FunctionId::Amort, 3, 3},
    {"amortrow", FunctionId::AmortRow, 4, 4},
    {"det", FunctionId::Det, 1, 1},
    {"inv", FunctionId::Inv, 1, 1},
    {"transpose", FunctionId::Transpose, 1, 1},
    {"trace", FunctionId::Trace, 1, 1},
    {"rank", FunctionId::Rank, 1, 1},
    {"rref", FunctionId::Rref, 1, 1},
    {"identity", FunctionId::Identity, 1, 2},
    {"dim", FunctionId::Dim, 1, 1},
    {"rows", FunctionId::Rows, 1, 1},
    {"cols", FunctionId::Cols, 1, 1},
    {"dot", FunctionId::Dot, 2, 2},
    {"cross", FunctionId::Cross, 2, 2},
    {"norm", FunctionId::Norm, 1, 2},
    {"convert", FunctionId::Convert, 3, 3},
    {"and", FunctionId::And, 2, kMaxArgs},
    {"or", FunctionId::Or, 2, kMaxArgs},
    {"xor", FunctionId::Xor, 2, kMaxArgs},
    {"not", FunctionId::Not, 1, 1},
    {"shl", FunctionId::Shl, 2, 2},
    {"shr", FunctionId::Shr, 2, 2},
    {"rotl", FunctionId::RotL, 2, 2},
    {"rotr", FunctionId::RotR, 2, 2},
    {"hex", FunctionId::Hex, 1, 1},
    {"bin", FunctionId::Bin, 1, 1},
    {"oct", FunctionId::Oct, 1, 1},
    {"dec", FunctionId::Dec, 1, 1},
    {"isprime", FunctionId::IsPrime, 1, 1},
    {"primefactors", FunctionId::PrimeFactors, 1, 1},
    {"divisors", FunctionId::Divisors, 1, 1},
    {"totient", FunctionId::Totient, 1, 1},
    {"primepi", FunctionId::PrimePi, 1, 1},
    {"nextprime", FunctionId::NextPrime, 1, 1},
    {"prevprime", FunctionId::PrevPrime, 1, 1},
    {"modinv", FunctionId::ModInv, 2, 2},
    {"modpow", FunctionId::ModPow, 3, 3},
    {"fib", FunctionId::Fib, 1, 1},
    {"lucas", FunctionId::Lucas, 1, 1},
    {"gamma", FunctionId::Gamma, 1, 1},
    {"lgamma", FunctionId::LGamma, 1, 1},
    {"erf", FunctionId::Erf, 1, 1},
    {"erfc", FunctionId::Erfc, 1, 1},
    {"beta", FunctionId::Beta, 2, 2},
    {"simplify", FunctionId::Simplify, 1, 1},
    {"expand", FunctionId::Expand, 1, 2},
    {"factor", FunctionId::Factor, 1, 2},
    {"diff", FunctionId::Diff, 1, 2},
    {"integrate", FunctionId::Integrate, 1, 2},
};

constexpr struct {
  const char* name;
  ConstantId id;
} kConstants[] = {
    {"pi", ConstantId::Pi},     {"e", ConstantId::E},         {"tau", ConstantId::Tau},
    {"inf", ConstantId::Inf},   {"ans", ConstantId::Ans},     {"i", ConstantId::ImaginaryUnit},
    {"true", ConstantId::True}, {"false", ConstantId::False},
};

constexpr int kFunctionCount = static_cast<int>(sizeof(kFunctions) / sizeof(kFunctions[0]));
constexpr int kConstantCount = static_cast<int>(sizeof(kConstants) / sizeof(kConstants[0]));

bool isAsciiLetter(const char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

bool matchName(const char* text, const int remaining, const char* name, const int nameLength) {
  if (remaining < nameLength) return false;
  if (std::memcmp(text, name, static_cast<size_t>(nameLength)) != 0) return false;
  if (remaining > nameLength && isAsciiLetter(text[nameLength])) return false;
  return true;
}

bool finiteArgs(const double* args, const int argc) {
  for (int i = 0; i < argc; ++i) {
    if (!std::isfinite(args[i])) return false;
  }
  return true;
}

bool finishResult(const double value, double& result, CalcError& error) {
  if (std::isnan(value)) {
    error = CalcError::Domain;
    return false;
  }
  if (std::isinf(value)) {
    error = CalcError::Overflow;
    return false;
  }
  result = value;
  error = CalcError::None;
  return true;
}

double toRadians(const double value, const AngleMode mode) {
  switch (mode) {
    case AngleMode::Degrees:
      return value * (kPi / 180.0);
    case AngleMode::Radians:
      return value;
    case AngleMode::Gradians:
      return value * (kPi / 200.0);
  }
  return value;
}

double fromRadians(const double value, const AngleMode mode) {
  switch (mode) {
    case AngleMode::Degrees:
      return value * (180.0 / kPi);
    case AngleMode::Radians:
      return value;
    case AngleMode::Gradians:
      return value * (200.0 / kPi);
  }
  return value;
}

double nextRandom01(uint32_t& state) {
  uint32_t x = state != 0 ? state : 0x9E3779B9u;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  state = x;
  return static_cast<double>(x >> 8) * (1.0 / 16777216.0);
}

bool safeInteger(const double value, long long& out) {
  if (!std::isfinite(value)) return false;
  if (std::floor(value) != value) return false;
  if (std::fabs(value) > kMaxSafeInteger) return false;
  out = static_cast<long long>(value);
  return true;
}

long long gcdLL(long long a, long long b) {
  if (a < 0) a = -a;
  if (b < 0) b = -b;
  while (b != 0) {
    const long long t = a % b;
    a = b;
    b = t;
  }
  return a;
}

bool logFactorial(const double n, double& out) {
  out = std::lgamma(n + 1.0);
  return std::isfinite(out);
}

bool binomial(const double nValue, const double rValue, const bool permutation, double& result, CalcError& error) {
  long long n = 0;
  long long r = 0;
  if (!safeInteger(nValue, n) || !safeInteger(rValue, r) || n < 0 || r < 0 || r > n) {
    error = CalcError::Domain;
    return false;
  }
  if (r == 0) {
    result = 1.0;
    return true;
  }
  if (!permutation && r > n - r) r = n - r;
  if (r > 100000) {
    error = CalcError::Overflow;
    return false;
  }
  double logValue = 0.0;
  double ln = 0.0;
  double lr = 0.0;
  if (!logFactorial(static_cast<double>(n), ln) || !logFactorial(static_cast<double>(r), lr)) {
    error = CalcError::Domain;
    return false;
  }
  double lnr = 0.0;
  if (!logFactorial(static_cast<double>(n - r), lnr)) {
    error = CalcError::Domain;
    return false;
  }
  logValue = permutation ? (ln - lnr) : (ln - lr - lnr);
  if (logValue > 709.782712893384) {
    error = CalcError::Overflow;
    return false;
  }
  double value = 1.0;
  if (permutation) {
    for (long long i = 0; i < r; ++i) value *= static_cast<double>(n - i);
  } else {
    for (long long i = 1; i <= r; ++i) {
      value *= static_cast<double>(n - r + i);
      value /= static_cast<double>(i);
      if (!std::isfinite(value)) {
        error = CalcError::Overflow;
        return false;
      }
    }
  }
  return finishResult(value, result, error);
}

}  // namespace

const FunctionInfo* functionInfo(const FunctionId id) {
  for (int i = 0; i < kFunctionCount; ++i) {
    if (kFunctions[i].id == id) return &kFunctions[i];
  }
  return nullptr;
}

bool findFunction(const char* name, const int length, FunctionId& id) {
  if (name == nullptr || length <= 0) return false;
  for (int i = 0; i < kFunctionCount; ++i) {
    const FunctionInfo& info = kFunctions[i];
    if (static_cast<int>(std::strlen(info.name)) == length &&
        std::memcmp(info.name, name, static_cast<size_t>(length)) == 0) {
      id = info.id;
      return true;
    }
  }
  return false;
}

bool findConstant(const char* name, const int length, ConstantId& id) {
  if (name == nullptr || length <= 0) return false;
  for (int i = 0; i < kConstantCount; ++i) {
    if (static_cast<int>(std::strlen(kConstants[i].name)) == length &&
        std::memcmp(kConstants[i].name, name, static_cast<size_t>(length)) == 0) {
      id = kConstants[i].id;
      return true;
    }
  }
  return false;
}

bool matchReservedIdentifier(const char* text, const int remaining, int& matchedLength) {
  int best = 0;
  for (int i = 0; i < kFunctionCount; ++i) {
    const int length = static_cast<int>(std::strlen(kFunctions[i].name));
    if (length > best && matchName(text, remaining, kFunctions[i].name, length)) best = length;
  }
  for (int i = 0; i < kConstantCount; ++i) {
    const int length = static_cast<int>(std::strlen(kConstants[i].name));
    if (length > best && matchName(text, remaining, kConstants[i].name, length)) best = length;
  }
  matchedLength = best;
  return best > 0;
}

bool applyFactorial(const double value, double& result, CalcError& error) {
  long long n = 0;
  if (!safeInteger(value, n) || n < 0) {
    error = CalcError::Domain;
    return false;
  }
  if (n > 170) {
    error = CalcError::Overflow;
    return false;
  }
  double out = 1.0;
  for (long long i = 2; i <= n; ++i) out *= static_cast<double>(i);
  result = out;
  error = CalcError::None;
  return true;
}

bool applyPercent(const double value, double& result, CalcError& error) {
  return finishResult(value / 100.0, result, error);
}

bool callBuiltin(const FunctionId id, const double* args, const int argc, const AngleMode angleMode, uint32_t& rngState,
                 double& result, CalcError& error) {
  error = CalcError::None;
  const FunctionInfo* info = functionInfo(id);
  if (info == nullptr || argc < info->minArgs || argc > info->maxArgs) {
    error = CalcError::ArgumentCount;
    return false;
  }
  if (!finiteArgs(args, argc)) {
    error = CalcError::Domain;
    return false;
  }

  switch (id) {
    case FunctionId::Abs:
      return finishResult(std::fabs(args[0]), result, error);
    case FunctionId::Sign:
      result = args[0] > 0.0 ? 1.0 : (args[0] < 0.0 ? -1.0 : 0.0);
      return true;
    case FunctionId::Min: {
      double v = args[0];
      for (int i = 1; i < argc; ++i) v = args[i] < v ? args[i] : v;
      result = v;
      return true;
    }
    case FunctionId::Max: {
      double v = args[0];
      for (int i = 1; i < argc; ++i) v = args[i] > v ? args[i] : v;
      result = v;
      return true;
    }
    case FunctionId::Floor:
      return finishResult(std::floor(args[0]), result, error);
    case FunctionId::Ceil:
      return finishResult(std::ceil(args[0]), result, error);
    case FunctionId::Round:
      return finishResult(std::round(args[0]), result, error);
    case FunctionId::Sqrt:
      if (args[0] < 0.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(std::sqrt(args[0]), result, error);
    case FunctionId::Cbrt:
      return finishResult(std::cbrt(args[0]), result, error);
    case FunctionId::Root: {
      const double x = args[0];
      const double n = args[1];
      if (n == 0.0) {
        error = CalcError::DivisionByZero;
        return false;
      }
      if (x == 0.0) {
        if (n < 0.0) {
          error = CalcError::DivisionByZero;
          return false;
        }
        result = 0.0;
        return true;
      }
      if (x < 0.0) {
        long long nInt = 0;
        if (!safeInteger(n, nInt) || (nInt % 2) == 0) {
          error = CalcError::Domain;
          return false;
        }
        return finishResult(-std::pow(-x, 1.0 / n), result, error);
      }
      return finishResult(std::pow(x, 1.0 / n), result, error);
    }
    case FunctionId::Exp:
      return finishResult(std::exp(args[0]), result, error);
    case FunctionId::Ln:
      if (args[0] <= 0.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(std::log(args[0]), result, error);
    case FunctionId::Log10:
      if (args[0] <= 0.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(std::log10(args[0]), result, error);
    case FunctionId::Log2:
      if (args[0] <= 0.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(std::log2(args[0]), result, error);
    case FunctionId::LogB: {
      const double base = args[0];
      const double x = args[1];
      if (base <= 0.0 || base == 1.0 || x <= 0.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(std::log(x) / std::log(base), result, error);
    }
    case FunctionId::Mod: {
      if (args[1] == 0.0) {
        error = CalcError::DivisionByZero;
        return false;
      }
      return finishResult(args[0] - args[1] * std::floor(args[0] / args[1]), result, error);
    }
    case FunctionId::Gcd: {
      long long g = 0;
      for (int i = 0; i < argc; ++i) {
        long long v = 0;
        if (!safeInteger(args[i], v)) {
          error = CalcError::Domain;
          return false;
        }
        g = gcdLL(g, v);
      }
      result = static_cast<double>(g);
      return true;
    }
    case FunctionId::Lcm: {
      long long l = 1;
      for (int i = 0; i < argc; ++i) {
        long long v = 0;
        if (!safeInteger(args[i], v)) {
          error = CalcError::Domain;
          return false;
        }
        if (v < 0) v = -v;
        if (v == 0) {
          l = 0;
          continue;
        }
        const long long g = gcdLL(l, v);
        const long long factor = v / g;
        if (factor != 0 && l > static_cast<long long>(kMaxSafeInteger / static_cast<double>(factor))) {
          error = CalcError::Overflow;
          return false;
        }
        l *= factor;
      }
      result = static_cast<double>(l);
      return true;
    }
    case FunctionId::NCr:
      return binomial(args[0], args[1], false, result, error);
    case FunctionId::NPr:
      return binomial(args[0], args[1], true, result, error);
    case FunctionId::Hypot:
      return finishResult(std::hypot(args[0], args[1]), result, error);
    case FunctionId::Rand:
      result = nextRandom01(rngState);
      return true;
    case FunctionId::Randint: {
      long long a = 0;
      long long b = 0;
      if (!safeInteger(args[0], a) || !safeInteger(args[1], b) || a > b) {
        error = CalcError::Domain;
        return false;
      }
      if (b - a > 2147483647LL) {
        error = CalcError::Overflow;
        return false;
      }
      const double span = static_cast<double>(b - a + 1);
      double value = static_cast<double>(a) + std::floor(nextRandom01(rngState) * span);
      if (value > static_cast<double>(b)) value = static_cast<double>(b);
      result = value;
      return true;
    }
    case FunctionId::Dms: {
      const double sign = args[0] < 0.0 ? -1.0 : 1.0;
      const double value = std::fabs(args[0]);
      const double degrees = std::floor(value);
      const double minutesFull = (value - degrees) * 60.0;
      const double minutes = std::floor(minutesFull);
      const double seconds = (minutesFull - minutes) * 60.0;
      return finishResult(sign * (degrees + minutes / 100.0 + seconds / 10000.0), result, error);
    }
    case FunctionId::ToDeg:
    case FunctionId::Deg:
      return finishResult(args[0] * (180.0 / kPi), result, error);
    case FunctionId::ToRad:
    case FunctionId::Rad:
      return finishResult(args[0] * (kPi / 180.0), result, error);
    case FunctionId::Sin:
      return finishResult(std::sin(toRadians(args[0], angleMode)), result, error);
    case FunctionId::Cos:
      return finishResult(std::cos(toRadians(args[0], angleMode)), result, error);
    case FunctionId::Tan: {
      const double radians = toRadians(args[0], angleMode);
      if (std::fabs(std::cos(radians)) < 1e-12) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(std::tan(radians), result, error);
    }
    case FunctionId::Asin:
      if (args[0] < -1.0 || args[0] > 1.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(fromRadians(std::asin(args[0]), angleMode), result, error);
    case FunctionId::Acos:
      if (args[0] < -1.0 || args[0] > 1.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(fromRadians(std::acos(args[0]), angleMode), result, error);
    case FunctionId::Atan:
      return finishResult(fromRadians(std::atan(args[0]), angleMode), result, error);
    case FunctionId::Atan2:
      if (args[0] == 0.0 && args[1] == 0.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(fromRadians(std::atan2(args[0], args[1]), angleMode), result, error);
    case FunctionId::Sec: {
      const double c = std::cos(toRadians(args[0], angleMode));
      if (std::fabs(c) < 1e-12) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(1.0 / c, result, error);
    }
    case FunctionId::Csc: {
      const double s = std::sin(toRadians(args[0], angleMode));
      if (std::fabs(s) < 1e-12) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(1.0 / s, result, error);
    }
    case FunctionId::Cot: {
      const double s = std::sin(toRadians(args[0], angleMode));
      if (std::fabs(s) < 1e-12) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(std::cos(toRadians(args[0], angleMode)) / s, result, error);
    }
    case FunctionId::Sinh:
      return finishResult(std::sinh(args[0]), result, error);
    case FunctionId::Cosh:
      return finishResult(std::cosh(args[0]), result, error);
    case FunctionId::Tanh:
      return finishResult(std::tanh(args[0]), result, error);
    case FunctionId::Sech: {
      const double c = std::cosh(args[0]);
      if (!std::isfinite(c)) {
        error = CalcError::Overflow;
        return false;
      }
      return finishResult(1.0 / c, result, error);
    }
    case FunctionId::Csch:
      if (args[0] == 0.0) {
        error = CalcError::DivisionByZero;
        return false;
      }
      return finishResult(1.0 / std::sinh(args[0]), result, error);
    case FunctionId::Coth:
      if (args[0] == 0.0) {
        error = CalcError::DivisionByZero;
        return false;
      }
      return finishResult(1.0 / std::tanh(args[0]), result, error);
    case FunctionId::Asinh:
      return finishResult(std::asinh(args[0]), result, error);
    case FunctionId::Acosh:
      if (args[0] < 1.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(std::acosh(args[0]), result, error);
    case FunctionId::Atanh:
      if (args[0] <= -1.0 || args[0] >= 1.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(std::atanh(args[0]), result, error);
    case FunctionId::Asech:
      if (args[0] <= 0.0 || args[0] > 1.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(std::acosh(1.0 / args[0]), result, error);
    case FunctionId::Acsch:
      if (args[0] == 0.0) {
        error = CalcError::DivisionByZero;
        return false;
      }
      return finishResult(std::asinh(1.0 / args[0]), result, error);
    case FunctionId::Acoth:
      if (args[0] >= -1.0 && args[0] <= 1.0) {
        error = CalcError::Domain;
        return false;
      }
      return finishResult(std::atanh(1.0 / args[0]), result, error);
    case FunctionId::Solve:
      error = CalcError::Unsupported;
      return false;
    case FunctionId::Re:
      result = args[0];
      return true;
    case FunctionId::Im:
      result = 0.0;
      return true;
    case FunctionId::Conj:
      result = args[0];
      return true;
    case FunctionId::Arg:
      result = args[0] < 0.0 ? kPi : 0.0;
      return true;
    case FunctionId::Polar:
      result = 0.0;
      return true;
    default:
      error = CalcError::Unsupported;
      return false;
    case FunctionId::Count:
      break;
  }
  error = CalcError::UnknownFunction;
  return false;
}

}  // namespace calc
