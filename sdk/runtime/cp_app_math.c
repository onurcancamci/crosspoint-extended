// Freestanding double-precision math runtime for CrossPoint apps. No firmware
// or toolchain libc/libm dependency; all functions are computed here and
// compared against the host libm by test/app_sdk.
#include <math.h>
#include <stdint.h>

typedef union {
  double d;
  uint64_t u;
} double_bits;

#define CP_PI 3.14159265358979323846264338327950288
#define CP_PI_2 1.57079632679489661923132169163975144
#define CP_PI_4 0.785398163397448309615660845819875721
#define CP_INV_PI 0.318309886183790671537767526745028724
#define CP_LN2 0.693147180559945309417232121458176568
#define CP_INV_LN2 1.44269504088896340735992468100189214
#define CP_LN10 2.30258509299404568401799145468436421
#define CP_SQRT2 1.41421356237309504880168872420969808

static double bits_to_double(uint64_t bits) {
  double_bits value;
  value.u = bits;
  return value.d;
}

static uint64_t double_to_bits(double value) {
  double_bits bits;
  bits.d = value;
  return bits.u;
}

static int is_nan(double x) { return x != x; }

static int is_inf(double x) {
  const uint64_t bits = double_to_bits(x) & 0x7fffffffffffffffULL;
  return bits == 0x7ff0000000000000ULL;
}

static int signbit_internal(double x) { return (double_to_bits(x) >> 63) != 0; }

static double make_nan(void) { return bits_to_double(0x7ff8000000000000ULL); }
static double make_inf(int negative) {
  return bits_to_double((negative ? 0xfff0000000000000ULL : 0x7ff0000000000000ULL));
}

double fabs(double x) { return bits_to_double(double_to_bits(x) & 0x7fffffffffffffffULL); }
float fabsf(float x) { return (float)fabs((double)x); }

double floor(double x) {
  if (is_nan(x) || is_inf(x) || x == 0.0) return x;
  if (fabs(x) >= 4503599627370496.0) return x;
  const long long truncated = (long long)x;
  double result = (double)truncated;
  if (result > x) result -= 1.0;
  return result;
}

double ceil(double x) {
  if (is_nan(x) || is_inf(x) || x == 0.0) return x;
  if (fabs(x) >= 4503599627370496.0) return x;
  const long long truncated = (long long)x;
  double result = (double)truncated;
  if (result < x) result += 1.0;
  return result;
}

double trunc(double x) {
  if (is_nan(x) || is_inf(x) || x == 0.0) return x;
  if (fabs(x) >= 4503599627370496.0) return x;
  return (double)(long long)x;
}

double round(double x) {
  if (is_nan(x) || is_inf(x) || x == 0.0) return x;
  if (fabs(x) >= 4503599627370496.0) return x;
  if (x >= 0.0) return floor(x + 0.5);
  return ceil(x - 0.5);
}

long long llround(double x) {
  if (is_nan(x) || is_inf(x)) return 0;
  return (long long)round(x);
}

long lround(double x) { return (long)llround(x); }

double frexp(double x, int* exponent) {
  if (exponent) *exponent = 0;
  if (is_nan(x) || is_inf(x) || x == 0.0) return x;
  uint64_t bits = double_to_bits(x);
  const int negative = (int)(bits >> 63);
  int expField = (int)((bits >> 52) & 0x7ff);
  uint64_t mantissa = bits & 0x000fffffffffffffULL;
  int e;
  if (expField == 0) {
    // Normalize a subnormal by shifting the mantissa left.
    int shift = 0;
    while ((mantissa & 0x0010000000000000ULL) == 0) {
      mantissa <<= 1;
      ++shift;
    }
    mantissa &= 0x000fffffffffffffULL;
    e = -1022 - shift;
  } else {
    e = expField - 1022;
  }
  bits = (negative ? 0x8000000000000000ULL : 0) | (0x3feULL << 52) | mantissa;
  if (exponent) *exponent = e;
  return bits_to_double(bits);
}

double ldexp(double x, int exponent) {
  if (is_nan(x) || is_inf(x) || x == 0.0) return x;
  if (exponent > 2099) return make_inf(signbit_internal(x));
  if (exponent < -2200) {
    // Continue scaling in two steps so subnormals round correctly.
    double half = ldexp(x, -1022);
    return ldexp(half, exponent + 1022);
  }
  // Scale in chunks no larger than 1022 to preserve subnormal handling.
  while (exponent > 1022) {
    x *= bits_to_double(0x7fe0000000000000ULL);  // 2^1023
    exponent -= 1023;
  }
  while (exponent < -1022) {
    x *= bits_to_double(0x0010000000000000ULL);  // 2^-1022
    exponent += 1022;
  }
  const int biased = exponent + 1023;
  const double scale = bits_to_double((uint64_t)biased << 52);
  return x * scale;
}

double fmod(double x, double y) {
  if (is_nan(x) || is_nan(y) || is_inf(x) || y == 0.0) return make_nan();
  if (is_inf(y)) return x;
  if (x == 0.0) return x;
  const int xNeg = signbit_internal(x);
  const int yNeg = signbit_internal(y);
  const double ax = fabs(x);
  const double ay = fabs(y);
  if (ax < ay) return x;
  // Binary long division keeps the result exact for normal magnitudes.
  double result = ax;
  double divisor = ay;
  int shift = 0;
  while (divisor <= result * 0.5) {
    divisor *= 2.0;
    ++shift;
  }
  while (shift >= 0) {
    if (result >= divisor) result -= divisor;
    divisor *= 0.5;
    --shift;
  }
  return (xNeg != yNeg) ? -result : result;
}

double sqrt(double x) {
  if (is_nan(x) || x == 0.0 || is_inf(x)) return x;
  if (x < 0.0) return make_nan();
  double guess = bits_to_double((double_to_bits(x) >> 1) + 0x1ff8000000000000ULL);
  for (int i = 0; i < 7; ++i) guess = 0.5 * (guess + x / guess);
  return guess;
}

double cbrt(double x) {
  if (is_nan(x) || is_inf(x) || x == 0.0) return x;
  const int negative = x < 0.0;
  x = fabs(x);
  double guess = exp(log(x) / 3.0);
  for (int i = 0; i < 5; ++i) guess = (2.0 * guess + x / (guess * guess)) / 3.0;
  return negative ? -guess : guess;
}

double exp(double x) {
  if (is_nan(x)) return x;
  if (is_inf(x)) return x > 0.0 ? x : 0.0;
  if (x > 709.782712893384) return make_inf(0);
  if (x < -745.1332191019412) return 0.0;
  const double kReal = floor(x * CP_INV_LN2 + 0.5);
  const int k = (int)kReal;
  const double r = x - kReal * CP_LN2;
  // 18-term Taylor series on |r| <= ln(2)/2 (~0.3466).
  double term = 1.0;
  double sum = 1.0;
  for (int n = 1; n <= 18; ++n) {
    term *= r / (double)n;
    sum += term;
  }
  return ldexp(sum, k);
}

double log(double x) {
  if (is_nan(x)) return x;
  if (x < 0.0) return make_nan();
  if (x == 0.0) return make_inf(1);
  if (is_inf(x)) return x;
  int exponent = 0;
  // Normalize subnormals first so frexp sees a normal number.
  if (x < 2.2250738585072014e-308) {
    x *= 18014398509481984.0;  // 2^54
    exponent -= 54;
  }
  double m = frexp(x, &exponent);
  // Move m into [sqrt(1/2), sqrt(2)] to make the atanh series fast.
  if (m < 0.70710678118654752440) {
    m *= 2.0;
    --exponent;
  }
  const double y = (m - 1.0) / (m + 1.0);
  const double y2 = y * y;
  double term = y;
  double sum = y;
  for (int n = 3; n <= 41; n += 2) {
    term *= y2;
    const double add = term / (double)n;
    sum += add;
    if (fabs(add) < 1e-19) break;
  }
  return 2.0 * sum + (double)exponent * CP_LN2;
}

double log10(double x) { return log(x) / CP_LN10; }
double log2(double x) { return log(x) / CP_LN2; }

double pow(double x, double y) {
  if (y == 0.0 || x == 1.0) return 1.0;
  if (is_nan(x) || is_nan(y)) return make_nan();
  if (x == 0.0) {
    if (y > 0.0) return 0.0;
    if (y < 0.0) return make_inf(0);
    return 1.0;
  }
  if (is_inf(y)) {
    const double ax = fabs(x);
    if (ax == 1.0) return 1.0;
    if ((ax < 1.0) == (y > 0.0)) return 0.0;
    return make_inf(0);
  }
  if (is_inf(x)) {
    if (x > 0.0) return y > 0.0 ? make_inf(0) : 0.0;
    // (-inf)^integer
    if (floor(y) == y) {
      const int odd = fabs(fmod(y, 2.0)) == 1.0;
      if (y > 0.0) return odd ? make_inf(1) : make_inf(0);
      return odd ? -0.0 : 0.0;
    }
    return make_nan();
  }
  const int yIsInteger = floor(y) == y && fabs(y) < 9007199254740992.0;
  if (x < 0.0) {
    if (!yIsInteger) return make_nan();
    const double magnitude = pow(-x, y);
    const int odd = fabs(fmod(y, 2.0)) == 1.0;
    return odd ? -magnitude : magnitude;
  }
  if (yIsInteger && fabs(y) <= 4096.0) {
    int n = (int)fabs(y);
    double result = 1.0;
    double base = x;
    while (n > 0) {
      if (n & 1) result *= base;
      base *= base;
      n >>= 1;
    }
    return y < 0.0 ? 1.0 / result : result;
  }
  return exp(y * log(x));
}

static void sin_cos_kernel(double x, double* outSin, double* outCos) {
  // Cody-Waite reduction by pi/2 using three split constants.
  static const double pio2_1 = 1.57079632673412561417e+00;
  static const double pio2_2 = 6.07710050650619224932e-11;
  static const double pio2_3 = 2.02226624879595063154e-21;
  if (fabs(x) > 1.0e14) x = fmod(x, 2.0 * CP_PI);
  const double qReal = floor(x * (2.0 / CP_PI) + 0.5);
  const long long q = (long long)qReal;
  double r = x - qReal * pio2_1;
  r -= qReal * pio2_2;
  r -= qReal * pio2_3;
  const double r2 = r * r;
  const double sinPoly =
      r * (1.0 +
           r2 * (-1.0 / 6.0 +
                 r2 * (1.0 / 120.0 + r2 * (-1.0 / 5040.0 + r2 * (1.0 / 362880.0 + r2 * (-1.0 / 39916800.0 +
                                                                                        r2 * (1.0 / 6227020800.0)))))));
  const double cosPoly =
      1.0 + r2 * (-1.0 / 2.0 +
                  r2 * (1.0 / 24.0 +
                        r2 * (-1.0 / 720.0 +
                              r2 * (1.0 / 40320.0 + r2 * (-1.0 / 3628800.0 +
                                                          r2 * (1.0 / 479001600.0 + r2 * (-1.0 / 87178291200.0)))))));
  const int quadrant = (int)(q & 3LL);
  if (quadrant == 0) {
    *outSin = sinPoly;
    *outCos = cosPoly;
  } else if (quadrant == 1) {
    *outSin = cosPoly;
    *outCos = -sinPoly;
  } else if (quadrant == 2) {
    *outSin = -sinPoly;
    *outCos = -cosPoly;
  } else {
    *outSin = -cosPoly;
    *outCos = sinPoly;
  }
}

double sin(double x) {
  if (is_nan(x) || is_inf(x)) return make_nan();
  if (x == 0.0) return x;
  double s, c;
  sin_cos_kernel(x, &s, &c);
  return s;
}

double cos(double x) {
  if (is_nan(x) || is_inf(x)) return make_nan();
  double s, c;
  sin_cos_kernel(x, &s, &c);
  return c;
}

double tan(double x) {
  if (is_nan(x) || is_inf(x)) return make_nan();
  if (x == 0.0) return x;
  double s, c;
  sin_cos_kernel(x, &s, &c);
  return s / c;
}

static double atan_series(double z) {
  const double z2 = z * z;
  double term = z;
  double sum = z;
  for (int n = 3; n <= 61; n += 2) {
    term *= -z2;
    const double add = term / (double)n;
    sum += add;
    if (fabs(add) < 1e-19) break;
  }
  return sum;
}

double atan(double x) {
  if (is_nan(x)) return x;
  if (is_inf(x)) return x > 0.0 ? CP_PI_2 : -CP_PI_2;
  const int negative = x < 0.0;
  x = fabs(x);
  double offset = 0.0;
  if (x > 1.0) {
    x = 1.0 / x;
    offset = CP_PI_2;
  }
  if (x > 0.41421356237309504880) {
    x = (x - 1.0) / (x + 1.0);
    offset += CP_PI_4;
  }
  const double result = offset + atan_series(x);
  return negative ? -result : result;
}

double atan2(double y, double x) {
  if (is_nan(x) || is_nan(y)) return make_nan();
  if (x == 0.0) {
    if (y > 0.0) return CP_PI_2;
    if (y < 0.0) return -CP_PI_2;
    return signbit_internal(x) ? (signbit_internal(y) ? -CP_PI : CP_PI) : 0.0;
  }
  if (y == 0.0) return x > 0.0 ? (signbit_internal(y) ? -0.0 : 0.0) : (signbit_internal(y) ? -CP_PI : CP_PI);
  if (is_inf(y) && is_inf(x)) {
    const double base = x > 0.0 ? CP_PI_4 : 3.0 * CP_PI_4;
    return y > 0.0 ? base : -base;
  }
  const double base = atan(y / x);
  if (x > 0.0) return base;
  if (y >= 0.0) return base + CP_PI;
  return base - CP_PI;
}

double asin(double x) {
  if (is_nan(x)) return x;
  if (x > 1.0 || x < -1.0) return make_nan();
  if (x == 1.0) return CP_PI_2;
  if (x == -1.0) return -CP_PI_2;
  return atan(x / sqrt(1.0 - x * x));
}

double acos(double x) {
  if (is_nan(x)) return x;
  if (x > 1.0 || x < -1.0) return make_nan();
  if (x == 1.0) return 0.0;
  if (x == -1.0) return CP_PI;
  return atan2(sqrt(1.0 - x * x), x);
}

double sinh(double x) {
  if (is_nan(x) || is_inf(x) || x == 0.0) return x;
  const double ax = fabs(x);
  if (ax > 709.782712893384) return x > 0.0 ? make_inf(0) : make_inf(1);
  if (ax < 1e-4) return x + x * x * x / 6.0;
  const double e = exp(ax);
  const double result = 0.5 * (e - 1.0 / e);
  return x < 0.0 ? -result : result;
}

double cosh(double x) {
  if (is_nan(x)) return x;
  if (is_inf(x)) return make_inf(0);
  const double ax = fabs(x);
  if (ax > 709.782712893384) return make_inf(0);
  const double e = exp(ax);
  return 0.5 * (e + 1.0 / e);
}

double tanh(double x) {
  if (is_nan(x) || x == 0.0) return x;
  const double ax = fabs(x);
  if (ax > 20.0) return x > 0.0 ? 1.0 : -1.0;
  const double e2 = exp(2.0 * ax);
  const double result = (e2 - 1.0) / (e2 + 1.0);
  return x < 0.0 ? -result : result;
}

double asinh(double x) {
  if (is_nan(x) || is_inf(x) || x == 0.0) return x;
  const double ax = fabs(x);
  double result;
  if (ax > 1e154) {
    result = log(ax) + CP_LN2;
  } else if (ax < 1e-4) {
    result = ax - ax * ax * ax / 6.0;
  } else {
    result = log(ax + sqrt(ax * ax + 1.0));
  }
  return x < 0.0 ? -result : result;
}

double acosh(double x) {
  if (is_nan(x)) return x;
  if (x < 1.0) return make_nan();
  if (x == 1.0) return 0.0;
  if (is_inf(x)) return x;
  if (x > 1e154) return log(x) + CP_LN2;
  return log(x + sqrt((x - 1.0) * (x + 1.0)));
}

double atanh(double x) {
  if (is_nan(x)) return x;
  if (x > 1.0 || x < -1.0) return make_nan();
  if (x == 1.0) return make_inf(0);
  if (x == -1.0) return make_inf(1);
  if (x == 0.0) return x;
  return 0.5 * log((1.0 + x) / (1.0 - x));
}

double hypot(double x, double y) {
  x = fabs(x);
  y = fabs(y);
  if (is_inf(x) || is_inf(y)) return make_inf(0);
  if (is_nan(x) || is_nan(y)) return make_nan();
  const double high = x > y ? x : y;
  const double low = x > y ? y : x;
  if (high == 0.0) return 0.0;
  const double ratio = low / high;
  return high * sqrt(1.0 + ratio * ratio);
}

double fmax(double x, double y) {
  if (is_nan(x)) return y;
  if (is_nan(y)) return x;
  return x > y ? x : y;
}

double fmin(double x, double y) {
  if (is_nan(x)) return y;
  if (is_nan(y)) return x;
  return x < y ? x : y;
}

static double erf_series(double x) {
  // erf(x) = 2/sqrt(pi) * sum (-1)^n x^(2n+1)/(n!(2n+1))
  const double x2 = x * x;
  double term = x;
  double sum = x;
  for (int n = 1; n < 80; ++n) {
    term *= -x2 / (double)n;
    const double add = term / (double)(2 * n + 1);
    sum += add;
    if (fabs(add) < fabs(sum) * 1e-17 || fabs(add) < 1e-300) break;
  }
  return 1.12837916709551257389615890312154517 * sum;
}

static double erfc_continued_fraction(double x) {
  // Incomplete gamma Q(1/2, x^2) continued fraction evaluated with Lentz.
  const double a = 0.5;
  const double z = x * x;
  const double tiny = 1e-300;
  double b = z + 1.0 - a;
  double c = 1.0 / tiny;
  double d = 1.0 / b;
  double h = d;
  for (int i = 1; i <= 200; ++i) {
    const double an = -(double)i * ((double)i - a);
    b += 2.0;
    d = an * d + b;
    if (fabs(d) < tiny) d = tiny;
    c = b + an / c;
    if (fabs(c) < tiny) c = tiny;
    d = 1.0 / d;
    const double delta = d * c;
    h *= delta;
    if (fabs(delta - 1.0) < 1e-16) break;
  }
  return exp(-z) * x * h / 1.77245385090551602729816748334114518;
}

double erf(double x) {
  if (is_nan(x)) return x;
  if (is_inf(x)) return x > 0.0 ? 1.0 : -1.0;
  if (x == 0.0) return x;
  const int negative = x < 0.0;
  const double ax = fabs(x);
  double result;
  if (ax < 2.0) {
    result = erf_series(ax);
  } else {
    result = 1.0 - erfc_continued_fraction(ax);
  }
  return negative ? -result : result;
}

double erfc(double x) {
  if (is_nan(x)) return x;
  if (is_inf(x)) return x > 0.0 ? 0.0 : 2.0;
  if (x == 0.0) return 1.0;
  if (x < 0.0) return 2.0 - erfc(-x);
  if (x < 2.0) return 1.0 - erf_series(x);
  return erfc_continued_fraction(x);
}

static void lanczos(double x, double* outLogGamma, int* outSign) {
  static const double coeffs[9] = {
      0.99999999999980993, 676.5203681218851,    -1259.1392167224028,   771.32342877765313,    -176.61502916214059,
      12.507343278686905,  -0.13857109526572012, 9.9843695780195716e-6, 1.5056327351493116e-7,
  };
  if (outSign) *outSign = 1;
  if (x < 0.5) {
    int sign = 1;
    const double reflected = 0.5 - x;
    double reflectedLog;
    int dummy;
    lanczos(1.0 - x, &reflectedLog, &dummy);
    const double s = sin(CP_PI * x);
    if (s < 0.0) sign = -1;
    const double logPi = 1.14472988584940017414342735135305871;
    if (outSign) *outSign = sign;
    if (outLogGamma) {
      *outLogGamma = logPi - log(fabs(s)) - reflectedLog;
    }
    (void)reflected;
    return;
  }
  const double z = x - 1.0;
  double sum = coeffs[0];
  for (int i = 1; i < 9; ++i) sum += coeffs[i] / (z + (double)i);
  const double t = z + 7.5;
  const double halfLog2Pi = 0.91893853320467274178032973640561764;
  if (outLogGamma) *outLogGamma = halfLog2Pi + (z + 0.5) * log(t) - t + log(fabs(sum));
}

double lgamma(double x) {
  if (is_nan(x)) return x;
  if (is_inf(x)) return make_inf(0);
  if (x <= 0.0 && floor(x) == x) return make_inf(0);
  double result = 0.0;
  lanczos(x, &result, 0);
  return result;
}

double tgamma(double x) {
  if (is_nan(x)) return x;
  if (is_inf(x)) return x > 0.0 ? make_inf(0) : make_nan();
  if (x <= 0.0 && floor(x) == x) return make_nan();
  if (x == 1.0 || x == 2.0) return 1.0;
  double logGamma = 0.0;
  int sign = 1;
  lanczos(x, &logGamma, &sign);
  if (logGamma > 709.782712893384) return sign < 0 ? make_inf(1) : make_inf(0);
  if (logGamma < -745.1332191019412) return sign < 0 ? -0.0 : 0.0;
  const double magnitude = exp(logGamma);
  return sign < 0 ? -magnitude : magnitude;
}

// Host-test aliases: test/app_sdk compares each implementation against the
// system libm without colliding with the standard symbol names.
#define CP_UNARY_ALIAS(name) \
  double cp_app_##name(double x) { return name(x); }
CP_UNARY_ALIAS(fabs)
CP_UNARY_ALIAS(floor)
CP_UNARY_ALIAS(ceil)
CP_UNARY_ALIAS(trunc)
CP_UNARY_ALIAS(round)
CP_UNARY_ALIAS(sqrt)
CP_UNARY_ALIAS(cbrt)
CP_UNARY_ALIAS(exp)
CP_UNARY_ALIAS(log)
CP_UNARY_ALIAS(log10)
CP_UNARY_ALIAS(log2)
CP_UNARY_ALIAS(sin)
CP_UNARY_ALIAS(cos)
CP_UNARY_ALIAS(tan)
CP_UNARY_ALIAS(asin)
CP_UNARY_ALIAS(acos)
CP_UNARY_ALIAS(atan)
CP_UNARY_ALIAS(sinh)
CP_UNARY_ALIAS(cosh)
CP_UNARY_ALIAS(tanh)
CP_UNARY_ALIAS(asinh)
CP_UNARY_ALIAS(acosh)
CP_UNARY_ALIAS(atanh)
CP_UNARY_ALIAS(erf)
CP_UNARY_ALIAS(erfc)
CP_UNARY_ALIAS(lgamma)
CP_UNARY_ALIAS(tgamma)
double cp_app_fmod(double x, double y) { return fmod(x, y); }
double cp_app_pow(double x, double y) { return pow(x, y); }
double cp_app_atan2(double y, double x) { return atan2(y, x); }
double cp_app_hypot(double x, double y) { return hypot(x, y); }
double cp_app_fmax(double x, double y) { return fmax(x, y); }
double cp_app_fmin(double x, double y) { return fmin(x, y); }
double cp_app_ldexp(double x, int e) { return ldexp(x, e); }
double cp_app_frexp(double x, int* e) { return frexp(x, e); }
long cp_app_lround(double x) { return lround(x); }
long long cp_app_llround(double x) { return llround(x); }
