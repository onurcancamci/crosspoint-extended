#include "CalcStats.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "CalcArena.h"
#include "CalcEval.h"
#include "CalcRational.h"

namespace calc {
namespace {

constexpr int kMaxDataCount = kMaxListLength;
constexpr double kPi = 3.14159265358979323846;

bool toDouble(const Value& value, double& out) {
  CalcError error = CalcError::None;
  return scalarToDouble(value, out, error);
}

bool collectNumbers(const Value* args, const int argc, ValueWorkspace& workspace, double* out, int& count,
                    CalcError& error) {
  count = 0;
  if (argc == 1 && args[0].kind == ValueKind::List) {
    const ValueList* list = workspace.listAt(args[0].payload.handle);
    if (list == nullptr) {
      error = CalcError::Domain;
      return false;
    }
    if (list->length > kMaxDataCount) {
      error = CalcError::TooComplex;
      return false;
    }
    for (int i = 0; i < list->length; ++i) {
      if (!toDouble(list->values()[i], out[count++])) {
        error = CalcError::Domain;
        return false;
      }
    }
    error = CalcError::None;
    return true;
  }
  for (int i = 0; i < argc; ++i) {
    if (args[i].kind == ValueKind::List) {
      error = CalcError::InvalidArgument;
      return false;
    }
    if (count >= kMaxDataCount) {
      error = CalcError::TooComplex;
      return false;
    }
    if (!toDouble(args[i], out[count++])) {
      error = CalcError::Domain;
      return false;
    }
  }
  error = CalcError::None;
  return count > 0;
}

double meanOf(const double* data, const int count) {
  if (count <= 0) return 0.0;
  double sum = 0.0;
  for (int i = 0; i < count; ++i) sum += data[i];
  return sum / count;
}

double varianceOf(const double* data, const int count, const bool sample, bool& ok) {
  ok = false;
  if (count <= (sample ? 1 : 0)) return 0.0;
  const double mean = meanOf(data, count);
  double sum = 0.0;
  for (int i = 0; i < count; ++i) {
    const double diff = data[i] - mean;
    sum += diff * diff;
  }
  ok = true;
  return sum / (count - (sample ? 1 : 0));
}

double normalPdf(const double x, const double mu, const double sigma) {
  const double z = (x - mu) / sigma;
  return std::exp(-0.5 * z * z) / (sigma * std::sqrt(2.0 * kPi));
}

double normalCdf(const double x, const double mu, const double sigma) {
  return 0.5 * std::erfc(-(x - mu) / (sigma * std::sqrt(2.0)));
}

double inverseNormalCdf(const double p) {
  // Peter Acklam's rational approximation (|error| < 1.15e-9).
  static constexpr double a[] = {-3.969683028665376e+01, 2.209460984245205e+02,  -2.759285104469687e+02,
                                 1.383577518672690e+02,  -3.066479806614716e+01, 2.506628277459239e+00};
  static constexpr double b[] = {-5.447609879822406e+01, 1.615858368580409e+02, -1.556989798598866e+02,
                                 6.680131188771972e+01, -1.328068155288572e+01};
  static constexpr double c[] = {-7.784894002430293e-03, -3.223964580411365e-01, -2.400758277161838e+00,
                                 -2.549732539343734e+00, 4.374664141464968e+00,  2.938163982698783e+00};
  static constexpr double d[] = {7.784695709041462e-03, 3.224671290700398e-01, 2.445134137142996e+00,
                                 3.754408661907416e+00};
  const double plow = 0.02425;
  const double phigh = 1.0 - plow;
  double x = 0.0;
  if (p < plow) {
    const double q = std::sqrt(-2.0 * std::log(p));
    x = (((((c[0] * q + c[1]) * q + c[2]) * q + c[3]) * q + c[4]) * q + c[5]) /
        ((((d[0] * q + d[1]) * q + d[2]) * q + d[3]) * q + 1.0);
  } else if (p <= phigh) {
    const double q = p - 0.5;
    const double r = q * q;
    x = (((((a[0] * r + a[1]) * r + a[2]) * r + a[3]) * r + a[4]) * r + a[5]) * q /
        (((((b[0] * r + b[1]) * r + b[2]) * r + b[3]) * r + b[4]) * r + 1.0);
  } else {
    const double q = std::sqrt(-2.0 * std::log(1.0 - p));
    x = -(((((c[0] * q + c[1]) * q + c[2]) * q + c[3]) * q + c[4]) * q + c[5]) /
        ((((d[0] * q + d[1]) * q + d[2]) * q + d[3]) * q + 1.0);
  }
  // Two Newton refinements.
  for (int iter = 0; iter < 2; ++iter) {
    const double e = normalCdf(x, 0.0, 1.0) - p;
    const double u = e * std::sqrt(2.0 * kPi) * std::exp(0.5 * x * x);
    x -= u / (1.0 + 0.5 * x * u);
  }
  return x;
}

double binomialPmf(const long long k, const long long n, const double p) {
  if (k < 0 || k > n) return 0.0;
  double logCoef = std::lgamma(static_cast<double>(n + 1)) - std::lgamma(static_cast<double>(k + 1)) -
                   std::lgamma(static_cast<double>(n - k + 1));
  if (p <= 0.0) return k == 0 ? 1.0 : 0.0;
  if (p >= 1.0) return k == n ? 1.0 : 0.0;
  return std::exp(logCoef + k * std::log(p) + (n - k) * std::log(1.0 - p));
}

bool makeList(ValueWorkspace& workspace, const double* values, const int count, Value& out, CalcError& error) {
  out = workspace.makeListValue(count);
  if (out.kind == ValueKind::Invalid) {
    error = CalcError::TooComplex;
    return false;
  }
  ValueList* list = workspace.listAt(out.payload.handle);
  for (int i = 0; i < count; ++i) list->values()[i] = Value::real(values[i]);
  error = CalcError::None;
  return true;
}

bool solveLinearSmall(double matrix[4][5], const int n, double* solution, CalcError& error) {
  for (int col = 0; col < n; ++col) {
    int pivot = col;
    double best = std::fabs(matrix[col][col]);
    for (int row = col + 1; row < n; ++row) {
      const double magnitude = std::fabs(matrix[row][col]);
      if (magnitude > best) {
        best = magnitude;
        pivot = row;
      }
    }
    if (best <= 1e-12) {
      error = CalcError::SingularSystem;
      return false;
    }
    if (pivot != col) {
      for (int k = 0; k <= n; ++k) std::swap(matrix[col][k], matrix[pivot][k]);
    }
    for (int row = 0; row < n; ++row) {
      if (row == col) continue;
      const double factor = matrix[row][col] / matrix[col][col];
      for (int k = col; k <= n; ++k) matrix[row][k] -= factor * matrix[col][k];
    }
  }
  for (int i = 0; i < n; ++i) solution[i] = matrix[i][n] / matrix[i][i];
  error = CalcError::None;
  return true;
}

bool extractPair(const Value* args, const int argc, ValueWorkspace& workspace, double* x, double* y, int& count,
                 CalcError& error) {
  if (argc != 2 || args[0].kind != ValueKind::List || args[1].kind != ValueKind::List) {
    error = CalcError::InvalidArgument;
    return false;
  }
  const ValueList* xs = workspace.listAt(args[0].payload.handle);
  const ValueList* ys = workspace.listAt(args[1].payload.handle);
  if (xs == nullptr || ys == nullptr || xs->length != ys->length || xs->length < 2) {
    error = CalcError::DimensionMismatch;
    return false;
  }
  count = xs->length;
  if (count > kMaxDataCount) {
    error = CalcError::TooComplex;
    return false;
  }
  for (int i = 0; i < count; ++i) {
    if (!toDouble(xs->values()[i], x[i]) || !toDouble(ys->values()[i], y[i])) {
      error = CalcError::Domain;
      return false;
    }
  }
  error = CalcError::None;
  return true;
}

bool financeRootRate(const double nper, const double pmt, const double pv, const double fv, const double type,
                     const double guess, double& out) {
  auto evaluate = [&](const double rate) {
    if (std::fabs(rate) < 1e-12) return pv + pmt * nper + fv;
    const double growth = std::pow(1.0 + rate, nper);
    return pv * growth + pmt * (1.0 + rate * type) * (growth - 1.0) / rate + fv;
  };
  double x = guess;
  for (int iter = 0; iter < 60; ++iter) {
    const double y = evaluate(x);
    if (!std::isfinite(y)) return false;
    if (std::fabs(y) < 1e-9) {
      out = x;
      return true;
    }
    const double h = 1e-6 * (1.0 + std::fabs(x));
    const double derivative = (evaluate(x + h) - evaluate(x - h)) / (2.0 * h);
    if (!std::isfinite(derivative) || std::fabs(derivative) < 1e-14) break;
    const double next = x - y / derivative;
    if (!std::isfinite(next) || next <= -0.999999) break;
    x = next;
  }
  // Bracketed fallback over a bounded interval.
  double lo = -0.99;
  double hi = 10.0;
  double flo = evaluate(lo);
  double fhi = evaluate(hi);
  if (!std::isfinite(flo) || !std::isfinite(fhi) || (flo > 0.0) == (fhi > 0.0)) return false;
  for (int iter = 0; iter < 120; ++iter) {
    const double mid = 0.5 * (lo + hi);
    const double fmid = evaluate(mid);
    if (std::fabs(fmid) < 1e-10 || (hi - lo) < 1e-14) {
      out = mid;
      return true;
    }
    if ((flo > 0.0) != (fmid > 0.0)) {
      hi = mid;
      fhi = fmid;
    } else {
      lo = mid;
      flo = fmid;
    }
  }
  out = 0.5 * (lo + hi);
  return std::isfinite(out);
}

int64_t gcdInt(int64_t a, int64_t b) {
  if (a < 0) a = -a;
  if (b < 0) b = -b;
  while (b != 0) {
    const int64_t t = a % b;
    a = b;
    b = t;
  }
  return a;
}

bool modMultiply(int64_t a, int64_t b, const int64_t mod, int64_t& out) {
  if (mod <= 0) return false;
  const long double product = static_cast<long double>(a) * static_cast<long double>(b);
  int64_t result = static_cast<int64_t>(std::fmod(product, static_cast<long double>(mod)));
  if (result < 0) result += mod;
  out = result;
  return true;
}

int64_t modPowInt(int64_t base, int64_t exponent, const int64_t mod) {
  if (mod <= 0 || exponent < 0) return -1;
  int64_t result = 1 % mod;
  int64_t factor = ((base % mod) + mod) % mod;
  while (exponent > 0) {
    if ((exponent & 1) != 0) modMultiply(result, factor, mod, result);
    modMultiply(factor, factor, mod, factor);
    exponent >>= 1;
  }
  return result;
}

bool isPrimeInt(const int64_t n) {
  if (n < 2) return false;
  if (n < 4) return true;
  if ((n % 2) == 0 || (n % 3) == 0) return false;
  for (int64_t i = 5; i * i <= n; i += 6) {
    if ((n % i) == 0 || (n % (i + 2)) == 0) return false;
    if (i > 100000000) break;
  }
  return true;
}

bool makeIntValue(const int64_t value, Value& out) {
  out = Value::rational(RationalNumber{value, 1});
  return true;
}

}  // namespace

bool statsBuiltin(const FunctionId id, const Value* args, const int argc, ValueWorkspace& workspace, Value& out,
                  CalcError& error) {
  const auto inputCapacity = [&workspace](const Value& value) -> int {
    if (value.kind != ValueKind::List) return 0;
    const ValueList* list = workspace.listAt(value.payload.handle);
    return list == nullptr ? 0 : list->length;
  };
  const auto numbersCapacity = [&inputCapacity](const Value* values, const int count) -> int {
    if (count == 1 && values[0].kind == ValueKind::List) return inputCapacity(values[0]);
    return count;
  };
  switch (id) {
    case FunctionId::Mean:
    case FunctionId::Median:
    case FunctionId::Mode:
    case FunctionId::Stdev:
    case FunctionId::StdevP:
    case FunctionId::Variance:
    case FunctionId::VarianceP:
    case FunctionId::Sort:
    case FunctionId::Sum:
    case FunctionId::Prod: {
      CalcArray<double> data;
      const int capacity = numbersCapacity(args, argc);
      if (capacity < 0 || !data.allocate(static_cast<size_t>(capacity))) {
        error = CalcError::TooComplex;
        return false;
      }
      double* values = data.data();
      int count = 0;
      if (!collectNumbers(args, argc, workspace, values, count, error)) return false;
      if (id == FunctionId::Mean) {
        out = Value::real(meanOf(values, count));
        return true;
      }
      if (id == FunctionId::Sort) {
        if (count > 1) std::sort(values, values + count);
        return makeList(workspace, values, count, out, error);
      }
      if (id == FunctionId::Sum) {
        double sum = 0.0;
        for (int i = 0; i < count; ++i) sum += values[i];
        out = Value::real(sum);
        return true;
      }
      if (id == FunctionId::Prod) {
        double product = 1.0;
        for (int i = 0; i < count; ++i) product *= values[i];
        out = Value::real(product);
        return true;
      }
      if (id == FunctionId::Median) {
        if (count <= 0) {
          error = CalcError::Domain;
          return false;
        }
        std::sort(values, values + count);
        const double value = (count % 2 == 1) ? values[count / 2] : 0.5 * (values[count / 2 - 1] + values[count / 2]);
        out = Value::real(value);
        return true;
      }
      if (id == FunctionId::Mode) {
        if (count <= 0) {
          error = CalcError::Domain;
          return false;
        }
        std::sort(values, values + count);
        double bestValue = values[0];
        int bestCount = 1;
        int currentCount = 1;
        for (int i = 1; i < count; ++i) {
          if (std::fabs(values[i] - values[i - 1]) <= 1e-12) {
            ++currentCount;
          } else {
            if (currentCount > bestCount) {
              bestCount = currentCount;
              bestValue = values[i - 1];
            }
            currentCount = 1;
          }
        }
        if (currentCount > bestCount) bestValue = values[count - 1];
        out = Value::real(bestValue);
        return true;
      }
      bool ok = false;
      const bool sample = id == FunctionId::Stdev || id == FunctionId::Variance;
      const double variance = varianceOf(values, count, sample, ok);
      if (!ok) {
        error = CalcError::Domain;
        return false;
      }
      out = Value::real(id == FunctionId::Stdev || id == FunctionId::StdevP ? std::sqrt(variance) : variance);
      return true;
    }
    case FunctionId::LinReg:
    case FunctionId::QuadReg:
    case FunctionId::ExpReg:
    case FunctionId::LogReg:
    case FunctionId::Correlation:
    case FunctionId::Covariance: {
      CalcArray<double> xs;
      CalcArray<double> ys;
      const int capacity = argc == 2 ? inputCapacity(args[0]) : 0;
      if (capacity < 0 || !xs.allocate(static_cast<size_t>(capacity)) || !ys.allocate(static_cast<size_t>(capacity))) {
        error = CalcError::TooComplex;
        return false;
      }
      double* xsData = xs.data();
      double* ysData = ys.data();
      int count = 0;
      if (!extractPair(args, argc, workspace, xsData, ysData, count, error)) return false;
      const double meanX = meanOf(xsData, count);
      const double meanY = meanOf(ysData, count);
      if (id == FunctionId::Covariance || id == FunctionId::Correlation) {
        double sxy = 0.0;
        double sxx = 0.0;
        double syy = 0.0;
        for (int i = 0; i < count; ++i) {
          const double dx = xsData[i] - meanX;
          const double dy = ysData[i] - meanY;
          sxy += dx * dy;
          sxx += dx * dx;
          syy += dy * dy;
        }
        if (id == FunctionId::Correlation) {
          if (sxx <= 0.0 || syy <= 0.0) {
            error = CalcError::Domain;
            return false;
          }
          out = Value::real(sxy / std::sqrt(sxx * syy));
        } else {
          out = Value::real(sxy / (count > 1 ? count - 1 : 1));
        }
        return true;
      }
      if (id == FunctionId::LogReg) {
        for (int i = 0; i < count; ++i) {
          if (xsData[i] <= 0.0) {
            error = CalcError::Domain;
            return false;
          }
          xsData[i] = std::log(xsData[i]);
        }
      } else if (id == FunctionId::ExpReg) {
        for (int i = 0; i < count; ++i) {
          if (ysData[i] <= 0.0) {
            error = CalcError::Domain;
            return false;
          }
          ysData[i] = std::log(ysData[i]);
        }
      }
      if (id == FunctionId::QuadReg) {
        double matrix[4][5] = {};
        for (int i = 0; i < count; ++i) {
          const double x = xsData[i];
          const double powers[5] = {1.0, x, x * x, x * x * x, x * x * x * x};
          for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) matrix[row][col] += powers[row + col];
            matrix[row][3] += powers[row] * ysData[i];
          }
        }
        double solution[3] = {};
        if (!solveLinearSmall(matrix, 3, solution, error)) return false;
        for (int i = 0; i < 3; ++i) {
          if (std::fabs(solution[i]) < 1e-12) solution[i] = 0.0;
        }
        const double ordered[3] = {solution[2], solution[1], solution[0]};
        return makeList(workspace, ordered, 3, out, error);
      }
      double sxx = 0.0;
      double sxy = 0.0;
      for (int i = 0; i < count; ++i) {
        const double dx = xsData[i] - meanX;
        const double dy = ysData[i] - meanY;
        sxx += dx * dx;
        sxy += dx * dy;
      }
      if (sxx <= 0.0) {
        error = CalcError::Domain;
        return false;
      }
      const double slope = sxy / sxx;
      const double intercept = meanY - slope * meanX;
      double normalizedSlope = std::fabs(slope) < 1e-12 ? 0.0 : slope;
      double normalizedIntercept = std::fabs(intercept) < 1e-12 ? 0.0 : intercept;
      if (id == FunctionId::ExpReg || id == FunctionId::LogReg) {
        const double coefficients[2] = {std::exp(intercept), normalizedSlope};
        return makeList(workspace, coefficients, 2, out, error);
      }
      const double coefficients[2] = {normalizedSlope, normalizedIntercept};
      return makeList(workspace, coefficients, 2, out, error);
    }
    case FunctionId::NormalPdf: {
      double x = 0.0;
      double mu = 0.0;
      double sigma = 1.0;
      if (argc < 1 || argc > 3 || !toDouble(args[0], x)) {
        error = CalcError::ArgumentCount;
        return false;
      }
      if (argc >= 2 && !toDouble(args[1], mu)) {
        error = CalcError::Domain;
        return false;
      }
      if (argc >= 3 && !toDouble(args[2], sigma)) {
        error = CalcError::Domain;
        return false;
      }
      if (sigma <= 0.0) {
        error = CalcError::Domain;
        return false;
      }
      out = Value::real(normalPdf(x, mu, sigma));
      return true;
    }
    case FunctionId::NormalCdf: {
      double values[4] = {0.0, 0.0, 0.0, 1.0};
      for (int i = 0; i < argc; ++i) {
        if (!toDouble(args[i], values[i])) {
          error = CalcError::Domain;
          return false;
        }
      }
      double lower = 0.0;
      double upper = 0.0;
      double mu = 0.0;
      double sigma = 1.0;
      if (argc == 1) {
        lower = -std::numeric_limits<double>::infinity();
        upper = values[0];
      } else if (argc == 2) {
        lower = values[0];
        upper = values[1];
      } else if (argc == 3) {
        lower = -std::numeric_limits<double>::infinity();
        upper = values[0];
        mu = values[1];
        sigma = values[2];
      } else {
        lower = values[0];
        upper = values[1];
        mu = values[2];
        sigma = values[3];
      }
      if (sigma <= 0.0) {
        error = CalcError::Domain;
        return false;
      }
      out = Value::real(normalCdf(upper, mu, sigma) - normalCdf(lower, mu, sigma));
      return true;
    }
    case FunctionId::InvNorm: {
      double p = 0.0;
      double mu = 0.0;
      double sigma = 1.0;
      if (argc < 1 || !toDouble(args[0], p)) {
        error = CalcError::ArgumentCount;
        return false;
      }
      if (argc >= 2 && !toDouble(args[1], mu)) {
        error = CalcError::Domain;
        return false;
      }
      if (argc >= 3 && !toDouble(args[2], sigma)) {
        error = CalcError::Domain;
        return false;
      }
      if (p <= 0.0 || p >= 1.0 || sigma <= 0.0) {
        error = CalcError::Domain;
        return false;
      }
      out = Value::real(mu + sigma * inverseNormalCdf(p));
      return true;
    }
    case FunctionId::BinomPdf:
    case FunctionId::BinomCdf: {
      if (argc != 3) {
        error = CalcError::ArgumentCount;
        return false;
      }
      double kValue = 0.0;
      double nValue = 0.0;
      double p = 0.0;
      if (!toDouble(args[0], kValue) || !toDouble(args[1], nValue) || !toDouble(args[2], p)) {
        error = CalcError::Domain;
        return false;
      }
      bool ok = false;
      const int64_t k = integerFromValue(args[0], ok);
      if (!ok) {
        error = CalcError::Domain;
        return false;
      }
      const int64_t n = integerFromValue(args[1], ok);
      if (!ok || n < 0 || n > 10000 || p < 0.0 || p > 1.0) {
        error = CalcError::Domain;
        return false;
      }
      if (id == FunctionId::BinomPdf) {
        if (k < 0 || k > n) {
          out = Value::real(0.0);
          return true;
        }
        out = Value::real(binomialPmf(k, n, p));
        return true;
      }
      if (k < 0) {
        out = Value::real(0.0);
        return true;
      }
      double sum = 0.0;
      const int64_t upper = k > n ? n : k;
      for (int64_t i = 0; i <= upper; ++i) sum += binomialPmf(i, n, p);
      out = Value::real(sum);
      return true;
    }
    case FunctionId::Pv:
    case FunctionId::Fv:
    case FunctionId::Pmt:
    case FunctionId::Nper: {
      double a = 0.0;
      double b = 0.0;
      double c = 0.0;
      double d = 0.0;
      double type = 0.0;
      if (argc < 3 || argc > 5 || !toDouble(args[0], a) || !toDouble(args[1], b) || !toDouble(args[2], c)) {
        error = CalcError::ArgumentCount;
        return false;
      }
      if (argc >= 4 && !toDouble(args[3], d)) {
        error = CalcError::Domain;
        return false;
      }
      if (argc >= 5 && !toDouble(args[4], type)) {
        error = CalcError::Domain;
        return false;
      }
      const double rate = a;
      if (id == FunctionId::Pv) {
        const double nper = b;
        const double pmt = c;
        const double fv = argc >= 4 ? d : 0.0;
        if (std::fabs(rate) < 1e-12) {
          out = Value::real(-(fv + pmt * nper));
        } else {
          const double growth = std::pow(1.0 + rate, nper);
          out = Value::real(-(fv + pmt * (1.0 + rate * type) * (growth - 1.0) / rate) / growth);
        }
        return true;
      }
      if (id == FunctionId::Fv) {
        const double nper = b;
        const double pmt = c;
        const double pv = argc >= 4 ? d : 0.0;
        if (std::fabs(rate) < 1e-12) {
          out = Value::real(-(pv + pmt * nper));
        } else {
          const double growth = std::pow(1.0 + rate, nper);
          out = Value::real(-(pv * growth + pmt * (1.0 + rate * type) * (growth - 1.0) / rate));
        }
        return true;
      }
      if (id == FunctionId::Pmt) {
        const double nper = b;
        const double pv = c;
        const double fv = argc >= 4 ? d : 0.0;
        if (std::fabs(rate) < 1e-12) {
          if (nper == 0.0) {
            error = CalcError::DivisionByZero;
            return false;
          }
          out = Value::real(-(pv + fv) / nper);
        } else {
          const double growth = std::pow(1.0 + rate, nper);
          out = Value::real(-(fv + pv * growth) * rate / ((1.0 + rate * type) * (growth - 1.0)));
        }
        return true;
      }
      const double pmt = b;
      const double pv = c;
      const double fv = argc >= 4 ? d : 0.0;
      if (std::fabs(rate) < 1e-12) {
        if (pmt == 0.0) {
          error = CalcError::DivisionByZero;
          return false;
        }
        out = Value::real(-(pv + fv) / pmt);
      } else {
        const double numerator = pmt * (1.0 + rate * type) - fv * rate;
        const double denominator = pmt * (1.0 + rate * type) + pv * rate;
        if (numerator / denominator <= 0.0) {
          error = CalcError::Domain;
          return false;
        }
        out = Value::real(std::log(numerator / denominator) / std::log(1.0 + rate));
      }
      return true;
    }
    case FunctionId::Rate: {
      double nper = 0.0;
      double pmt = 0.0;
      double pv = 0.0;
      double fv = 0.0;
      double type = 0.0;
      double guess = 0.1;
      if (argc < 3 || argc > 6 || !toDouble(args[0], nper) || !toDouble(args[1], pmt) || !toDouble(args[2], pv)) {
        error = CalcError::ArgumentCount;
        return false;
      }
      if (argc >= 4 && !toDouble(args[3], fv)) {
        error = CalcError::Domain;
        return false;
      }
      if (argc >= 5 && !toDouble(args[4], type)) {
        error = CalcError::Domain;
        return false;
      }
      if (argc >= 6 && !toDouble(args[5], guess)) {
        error = CalcError::Domain;
        return false;
      }
      double rate = 0.0;
      if (!financeRootRate(nper, pmt, pv, fv, type, guess, rate)) {
        error = CalcError::NotConverged;
        return false;
      }
      out = Value::real(rate);
      return true;
    }
    case FunctionId::Npv: {
      double rate = 0.0;
      if (argc < 2 || !toDouble(args[0], rate) || rate <= -1.0) {
        error = CalcError::Domain;
        return false;
      }
      CalcArray<double> values;
      const int capacity = numbersCapacity(args + 1, argc - 1);
      if (capacity < 0 || !values.allocate(static_cast<size_t>(capacity))) {
        error = CalcError::TooComplex;
        return false;
      }
      int count = 0;
      if (!collectNumbers(args + 1, argc - 1, workspace, values.data(), count, error)) return false;
      double sum = 0.0;
      for (int i = 0; i < count; ++i) sum += values.data()[i] / std::pow(1.0 + rate, i + 1);
      out = Value::real(sum);
      return true;
    }
    case FunctionId::Irr: {
      if (argc < 1 || argc > 2) {
        error = CalcError::ArgumentCount;
        return false;
      }
      CalcArray<double> values;
      const int capacity = numbersCapacity(args, 1);
      if (capacity < 0 || !values.allocate(static_cast<size_t>(capacity))) {
        error = CalcError::TooComplex;
        return false;
      }
      int count = 0;
      if (!collectNumbers(args, 1, workspace, values.data(), count, error)) return false;
      double guess = 0.1;
      if (argc == 2 && !toDouble(args[1], guess)) {
        error = CalcError::Domain;
        return false;
      }
      const double* cashflows = values.data();
      auto npvAt = [&](const double rate) {
        double sum = 0.0;
        for (int i = 0; i < count; ++i) sum += cashflows[i] / std::pow(1.0 + rate, i);
        return sum;
      };
      double x = guess;
      bool converged = false;
      for (int iter = 0; iter < 60; ++iter) {
        const double y = npvAt(x);
        if (!std::isfinite(y)) break;
        if (std::fabs(y) < 1e-9) {
          converged = true;
          break;
        }
        const double h = 1e-6 * (1.0 + std::fabs(x));
        const double derivative = (npvAt(x + h) - npvAt(x - h)) / (2.0 * h);
        if (!std::isfinite(derivative) || std::fabs(derivative) < 1e-14) break;
        const double next = x - y / derivative;
        if (!std::isfinite(next) || next <= -1.0) break;
        x = next;
      }
      if (!converged) {
        double lo = -0.99;
        double hi = 10.0;
        double flo = npvAt(lo);
        double fhi = npvAt(hi);
        if (!std::isfinite(flo) || !std::isfinite(fhi) || (flo > 0.0) == (fhi > 0.0)) {
          error = CalcError::NotConverged;
          return false;
        }
        for (int iter = 0; iter < 120; ++iter) {
          const double mid = 0.5 * (lo + hi);
          const double fmid = npvAt(mid);
          if (std::fabs(fmid) < 1e-10 || hi - lo < 1e-14) {
            x = mid;
            converged = true;
            break;
          }
          if ((flo > 0.0) != (fmid > 0.0)) {
            hi = mid;
            fhi = fmid;
          } else {
            lo = mid;
            flo = fmid;
          }
        }
      }
      if (!converged) {
        error = CalcError::NotConverged;
        return false;
      }
      out = Value::real(x);
      return true;
    }
    case FunctionId::PoissonPdf:
    case FunctionId::PoissonCdf:
    case FunctionId::GeomPdf:
    case FunctionId::GeomCdf: {
      if (argc != 2) {
        error = CalcError::ArgumentCount;
        return false;
      }
      int64_t k = 0;
      bool ok = false;
      k = integerFromValue(args[0], ok);
      double param = 0.0;
      if (!ok || !toDouble(args[1], param)) {
        error = CalcError::Domain;
        return false;
      }
      if (id == FunctionId::PoissonPdf || id == FunctionId::PoissonCdf) {
        if (param <= 0.0 || k < 0 || k > 100000) {
          error = CalcError::Domain;
          return false;
        }
        auto pmf = [&](const int64_t value) {
          return std::exp(-param + static_cast<double>(value) * std::log(param) -
                          std::lgamma(static_cast<double>(value + 1)));
        };
        if (id == FunctionId::PoissonPdf) {
          out = Value::real(pmf(k));
          return true;
        }
        double sum = 0.0;
        for (int64_t i = 0; i <= k; ++i) sum += pmf(i);
        out = Value::real(sum);
        return true;
      }
      if (param <= 0.0 || param > 1.0 || k < 1 || k > 100000) {
        error = CalcError::Domain;
        return false;
      }
      if (id == FunctionId::GeomPdf) {
        out = Value::real(std::pow(1.0 - param, static_cast<double>(k - 1)) * param);
        return true;
      }
      out = Value::real(1.0 - std::pow(1.0 - param, static_cast<double>(k)));
      return true;
    }
    case FunctionId::Amort:
    case FunctionId::AmortRow: {
      if (argc < 3 || argc > 4) {
        error = CalcError::ArgumentCount;
        return false;
      }
      double rate = 0.0;
      double nper = 0.0;
      double pv = 0.0;
      double period = 0.0;
      if (!toDouble(args[0], rate) || !toDouble(args[1], nper) || !toDouble(args[2], pv)) {
        error = CalcError::Domain;
        return false;
      }
      bool ok = false;
      if (id == FunctionId::AmortRow) {
        if (argc != 4 || !toDouble(args[3], period)) {
          error = CalcError::ArgumentCount;
          return false;
        }
        ok = false;
        const int64_t periodInt = integerFromValue(args[3], ok);
        if (!ok || periodInt < 1) {
          error = CalcError::Domain;
          return false;
        }
        period = static_cast<double>(periodInt);
      }
      const int64_t nperInt = integerFromValue(args[1], ok);
      if (!ok || nperInt < 1 || nperInt > 100000) {
        error = CalcError::Domain;
        return false;
      }
      double payment = 0.0;
      if (std::fabs(rate) < 1e-12) {
        if (nper == 0.0) {
          error = CalcError::DivisionByZero;
          return false;
        }
        payment = -(pv) / nper;
      } else {
        const double growth = std::pow(1.0 + rate, nper);
        payment = -(pv * growth) * rate / (growth - 1.0);
      }
      const double positivePayment = -payment;
      if (id == FunctionId::Amort) {
        const double totalPaid = positivePayment * nper;
        const double totalInterest = totalPaid - pv;
        const double coefficients[3] = {positivePayment, totalInterest, totalPaid};
        return makeList(workspace, coefficients, 3, out, error);
      }
      if (period > nper) {
        error = CalcError::Domain;
        return false;
      }
      double balance = pv;
      for (int64_t i = 1; i <= static_cast<int64_t>(period); ++i) {
        const double interest = balance * rate;
        const double principal = positivePayment - interest;
        balance -= principal;
        if (i == static_cast<int64_t>(period)) {
          const double row[4] = {positivePayment, interest, principal, balance};
          return makeList(workspace, row, 4, out, error);
        }
      }
      error = CalcError::Domain;
      return false;
    }
    default:
      break;
  }
  error = CalcError::Unsupported;
  return false;
}

bool numberTheoryBuiltin(const FunctionId id, const Value* args, const int argc, ValueWorkspace& workspace,
                         const NumberFormatSettings& settings, Value& out, CalcError& error) {
  error = CalcError::None;
  if (id == FunctionId::Gamma || id == FunctionId::LGamma || id == FunctionId::Erf || id == FunctionId::Erfc) {
    double x = 0.0;
    if (argc != 1 || !toDouble(args[0], x)) {
      error = CalcError::ArgumentCount;
      return false;
    }
    double result = 0.0;
    if (id == FunctionId::Gamma) result = std::tgamma(x);
    if (id == FunctionId::LGamma) result = std::lgamma(x);
    if (id == FunctionId::Erf) result = std::erf(x);
    if (id == FunctionId::Erfc) result = std::erfc(x);
    if (!std::isfinite(result)) {
      error = std::isnan(result) ? CalcError::Domain : CalcError::Overflow;
      return false;
    }
    out = Value::real(result);
    return true;
  }
  if (id == FunctionId::Beta) {
    double a = 0.0;
    double b = 0.0;
    if (argc != 2 || !toDouble(args[0], a) || !toDouble(args[1], b) || a <= 0.0 || b <= 0.0) {
      error = CalcError::Domain;
      return false;
    }
    out = Value::real(std::exp(std::lgamma(a) + std::lgamma(b) - std::lgamma(a + b)));
    return true;
  }
  if (id == FunctionId::Hex || id == FunctionId::Bin || id == FunctionId::Oct || id == FunctionId::Dec) {
    if (argc != 1) {
      error = CalcError::ArgumentCount;
      return false;
    }
    int64_t value = 0;
    bool ok = false;
    value = integerFromValue(args[0], ok);
    if (!ok) {
      error = CalcError::Domain;
      return false;
    }
    const NumberBase base = id == FunctionId::Hex   ? NumberBase::Hex
                            : id == FunctionId::Bin ? NumberBase::Bin
                            : id == FunctionId::Oct ? NumberBase::Oct
                                                    : NumberBase::Dec;
    char text[kMaxTextLength + 1];
    if (formatIntegerBase(value, base, settings.bitWidth, text, sizeof(text)) <= 0) {
      error = CalcError::TooComplex;
      return false;
    }
    out = workspace.makeTextValue(text);
    if (out.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    return true;
  }
  if (id == FunctionId::Fib || id == FunctionId::Lucas) {
    int64_t n = 0;
    bool ok = false;
    if (argc != 1) {
      error = CalcError::ArgumentCount;
      return false;
    }
    n = integerFromValue(args[0], ok);
    if (!ok || n < 0) {
      error = CalcError::Domain;
      return false;
    }
    if (n > 90) {
      error = CalcError::Overflow;
      return false;
    }
    int64_t a = 0;
    int64_t b = 1;
    if (id == FunctionId::Lucas) {
      a = 2;
      b = 1;
    }
    for (int64_t i = 0; i < n; ++i) {
      const int64_t next = a + b;
      a = b;
      b = next;
    }
    return makeIntValue(a, out);
  }
  if (id == FunctionId::ModPow) {
    int64_t base = 0;
    int64_t exponent = 0;
    int64_t mod = 0;
    bool ok = false;
    if (argc != 3) {
      error = CalcError::ArgumentCount;
      return false;
    }
    base = integerFromValue(args[0], ok);
    if (!ok) {
      error = CalcError::Domain;
      return false;
    }
    exponent = integerFromValue(args[1], ok);
    if (!ok || exponent < 0) {
      error = CalcError::Domain;
      return false;
    }
    mod = integerFromValue(args[2], ok);
    if (!ok || mod <= 0) {
      error = CalcError::Domain;
      return false;
    }
    return makeIntValue(modPowInt(base, exponent, mod), out);
  }
  if (id == FunctionId::ModInv) {
    int64_t a = 0;
    int64_t mod = 0;
    bool ok = false;
    if (argc != 2) {
      error = CalcError::ArgumentCount;
      return false;
    }
    a = integerFromValue(args[0], ok);
    if (!ok) {
      error = CalcError::Domain;
      return false;
    }
    mod = integerFromValue(args[1], ok);
    if (!ok || mod <= 1) {
      error = CalcError::Domain;
      return false;
    }
    if (gcdInt(a, mod) != 1) {
      error = CalcError::Domain;
      return false;
    }
    int64_t oldR = ((a % mod) + mod) % mod;
    int64_t r = mod;
    int64_t oldS = 1;
    int64_t s = 0;
    while (r != 0) {
      const int64_t quotient = oldR / r;
      const int64_t newR = oldR - quotient * r;
      oldR = r;
      r = newR;
      const int64_t newS = oldS - quotient * s;
      oldS = s;
      s = newS;
    }
    int64_t inverse = oldS % mod;
    if (inverse < 0) inverse += mod;
    return makeIntValue(inverse, out);
  }
  if (id == FunctionId::IsPrime || id == FunctionId::NextPrime || id == FunctionId::PrevPrime ||
      id == FunctionId::Totient || id == FunctionId::PrimePi || id == FunctionId::PrimeFactors ||
      id == FunctionId::Divisors) {
    int64_t n = 0;
    bool ok = false;
    if (argc != 1) {
      error = CalcError::ArgumentCount;
      return false;
    }
    n = integerFromValue(args[0], ok);
    if (!ok) {
      error = CalcError::Domain;
      return false;
    }
    if (id == FunctionId::IsPrime) {
      out = Value::boolean(isPrimeInt(n));
      return true;
    }
    if (id == FunctionId::NextPrime) {
      int64_t candidate = n < 2 ? 2 : n + 1;
      if (candidate <= 2) candidate = 2;
      while (!isPrimeInt(candidate)) ++candidate;
      return makeIntValue(candidate, out);
    }
    if (id == FunctionId::PrevPrime) {
      if (n <= 2) {
        error = CalcError::Domain;
        return false;
      }
      int64_t candidate = n - 1;
      while (candidate >= 2 && !isPrimeInt(candidate)) --candidate;
      if (candidate < 2) {
        error = CalcError::Domain;
        return false;
      }
      return makeIntValue(candidate, out);
    }
    if (id == FunctionId::Totient) {
      if (n <= 0) {
        error = CalcError::Domain;
        return false;
      }
      int64_t result = n;
      int64_t remaining = n;
      for (int64_t p = 2; p * p <= remaining; ++p) {
        if ((remaining % p) != 0) continue;
        while ((remaining % p) == 0) remaining /= p;
        result -= result / p;
      }
      if (remaining > 1) result -= result / remaining;
      return makeIntValue(result, out);
    }
    if (id == FunctionId::PrimePi) {
      if (n < 0 || n > 100000) {
        error = CalcError::Domain;
        return false;
      }
      int count = 0;
      for (int64_t i = 2; i <= n; ++i) {
        if (isPrimeInt(i)) ++count;
      }
      return makeIntValue(count, out);
    }
    if (id == FunctionId::PrimeFactors || id == FunctionId::Divisors) {
      if (n <= 0 || n > 1000000000000LL) {
        error = CalcError::Domain;
        return false;
      }
      int64_t factors[64] = {};
      int factorCount = 0;
      int64_t remaining = n;
      for (int64_t p = 2; p * p <= remaining && factorCount < 64; p += (p == 2 ? 1 : 2)) {
        while ((remaining % p) == 0 && factorCount < 64) {
          factors[factorCount++] = p;
          remaining /= p;
        }
      }
      if (remaining > 1 && factorCount < 64) factors[factorCount++] = remaining;
      if (id == FunctionId::PrimeFactors) {
        if (factorCount == 0) factorCount = 1;
        out = workspace.makeListValue(factorCount);
        if (out.kind == ValueKind::Invalid) {
          error = CalcError::TooComplex;
          return false;
        }
        ValueList* list = workspace.listAt(out.payload.handle);
        for (int i = 0; i < factorCount; ++i) list->values()[i] = Value::rational(RationalNumber{factors[i], 1});
        return true;
      }
      int64_t divisors[256] = {};
      int divisorCount = 0;
      if (n == 1) divisors[divisorCount++] = 1;
      for (int64_t i = 1; i * i <= n && divisorCount < 254; ++i) {
        if ((n % i) != 0) continue;
        divisors[divisorCount++] = i;
        if (i != n / i) divisors[divisorCount++] = n / i;
      }
      std::sort(divisors, divisors + divisorCount);
      out = workspace.makeListValue(divisorCount);
      if (out.kind == ValueKind::Invalid) {
        error = CalcError::TooComplex;
        return false;
      }
      ValueList* list = workspace.listAt(out.payload.handle);
      for (int i = 0; i < divisorCount; ++i) list->values()[i] = Value::rational(RationalNumber{divisors[i], 1});
      return true;
    }
  }
  error = CalcError::Unsupported;
  return false;
}

}  // namespace calc
