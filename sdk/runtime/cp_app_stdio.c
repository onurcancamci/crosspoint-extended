// Freestanding stdio/strto runtime for CrossPoint apps: snprintf (integer and
// exact-double decimal formatting), sscanf, strtol/strtoul/strtod.
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CP_MAX_PRECISION 200
#define CP_BIG_LIMBS 80
#define CP_BIG_BASE 1000000000u
#define CP_DEC_BUFFER (CP_BIG_LIMBS * 9 + 1)
#define CP_BODY_BUFFER 760

typedef struct BigInt {
  uint32_t limbs[CP_BIG_LIMBS];
  int length;
} BigInt;

static void big_set_u64(BigInt* value, uint64_t number) {
  value->length = 0;
  if (number == 0) {
    value->limbs[0] = 0;
    value->length = 1;
    return;
  }
  while (number != 0 && value->length < CP_BIG_LIMBS) {
    value->limbs[value->length++] = (uint32_t)(number % CP_BIG_BASE);
    number /= CP_BIG_BASE;
  }
}

static void big_trim(BigInt* value) {
  while (value->length > 1 && value->limbs[value->length - 1] == 0) --value->length;
}

static int big_mul_small(BigInt* value, uint32_t factor) {
  uint64_t carry = 0;
  for (int i = 0; i < value->length; ++i) {
    const uint64_t product = (uint64_t)value->limbs[i] * factor + carry;
    value->limbs[i] = (uint32_t)(product % CP_BIG_BASE);
    carry = product / CP_BIG_BASE;
  }
  while (carry != 0) {
    if (value->length >= CP_BIG_LIMBS) return 0;
    value->limbs[value->length++] = (uint32_t)(carry % CP_BIG_BASE);
    carry /= CP_BIG_BASE;
  }
  return 1;
}

static void big_add_small(BigInt* value, uint32_t addend) {
  uint64_t carry = addend;
  int i = 0;
  while (carry != 0 && i < value->length) {
    const uint64_t sum = (uint64_t)value->limbs[i] + carry;
    value->limbs[i] = (uint32_t)(sum % CP_BIG_BASE);
    carry = sum / CP_BIG_BASE;
    ++i;
  }
  while (carry != 0) {
    if (value->length >= CP_BIG_LIMBS) return;
    value->limbs[value->length++] = (uint32_t)(carry % CP_BIG_BASE);
    carry /= CP_BIG_BASE;
  }
}

// Multiply by 2^shift (shift >= 0). Returns 0 if the fixed buffer overflows.
static int big_mul_pow2(BigInt* value, int shift) {
  while (shift > 0) {
    const int chunk = shift > 29 ? 29 : shift;
    if (!big_mul_small(value, 1u << chunk)) return 0;
    shift -= chunk;
  }
  return 1;
}

static int big_mul_pow5(BigInt* value, int shift) {
  while (shift > 0) {
    const int chunk = shift > 12 ? 12 : shift;
    uint32_t factor = 1;
    for (int i = 0; i < chunk; ++i) factor *= 5u;
    if (!big_mul_small(value, factor)) return 0;
    shift -= chunk;
  }
  return 1;
}

// Divide by 2^shift with round-to-nearest-even. This is used for values with
// negative binary exponents (fractions/subnormals) and needs no decimal
// remainder storage: repeated halving exposes the remainder bits LSB first.
static void big_div_pow2_round(BigInt* value, int shift) {
  if (shift <= 0) return;
  int lastRemainder = 0;
  int sticky = 0;
  for (int step = 0; step < shift; ++step) {
    uint64_t remainder = 0;
    for (int i = value->length - 1; i >= 0; --i) {
      const uint64_t current = remainder * CP_BIG_BASE + value->limbs[i];
      value->limbs[i] = (uint32_t)(current / 2u);
      remainder = current & 1u;
    }
    big_trim(value);
    if (step < shift - 1) {
      sticky |= lastRemainder;
    }
    lastRemainder = (int)remainder;
  }
  if (lastRemainder && (sticky || (value->limbs[0] & 1u))) {
    big_add_small(value, 1u);
  }
}

static int big_to_decimal(const BigInt* value, char* out) {
  int position = 0;
  int top = value->length - 1;
  while (top > 0 && value->limbs[top] == 0) --top;
  uint32_t topLimb = value->limbs[top];
  char reversed[12];
  int count = 0;
  if (topLimb == 0) {
    reversed[count++] = '0';
  } else {
    while (topLimb != 0) {
      reversed[count++] = (char)('0' + topLimb % 10u);
      topLimb /= 10u;
    }
  }
  while (count > 0) out[position++] = reversed[--count];
  for (int i = top - 1; i >= 0; --i) {
    uint32_t limb = value->limbs[i];
    char block[9];
    for (int j = 8; j >= 0; --j) {
      block[j] = (char)('0' + limb % 10u);
      limb /= 10u;
    }
    for (int j = 0; j < 9; ++j) out[position++] = block[j];
  }
  out[position] = '\0';
  return position;
}

// Converts |x| * 10^scale to a rounded decimal integer string. scale >= 0.
// Returns false only for non-finite values or buffer overflow.
static int scaled_integer_digits(double x, int scale, char* digits) {
  uint64_t bits;
  memcpy(&bits, &x, sizeof(bits));
  bits &= 0x7fffffffffffffffULL;
  const int expField = (int)((bits >> 52) & 0x7ff);
  const uint64_t fraction = bits & 0x000fffffffffffffULL;
  uint64_t mantissa;
  int binaryExponent;
  if (expField == 0) {
    mantissa = fraction;
    binaryExponent = -1074;
  } else {
    mantissa = (1ULL << 52) | fraction;
    binaryExponent = expField - 1075;
  }
  BigInt value;
  big_set_u64(&value, mantissa);
  const int binaryShift = binaryExponent + scale;
  if (scale > 0 && !big_mul_pow5(&value, scale)) return 0;
  if (binaryShift > 0) {
    if (!big_mul_pow2(&value, binaryShift)) return 0;
  } else if (binaryShift < 0) {
    big_div_pow2_round(&value, -binaryShift);
  }
  big_to_decimal(&value, digits);
  return 1;
}

static double power10(int exponent) {
  static const double positive[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                                    1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
  if (exponent >= 0) {
    double result = 1.0;
    while (exponent > 22) {
      result *= 1e22;
      exponent -= 22;
    }
    return result * positive[exponent];
  }
  double result = 1.0;
  int e = -exponent;
  while (e > 22) {
    result *= 1e-22;
    e -= 22;
  }
  return result / positive[e];
}

static const char* parse_inf_nan(const char* text, double* out) {
  const char* p = text;
  int negative = 0;
  if (*p == '+' || *p == '-') {
    negative = *p == '-';
    ++p;
  }
  if ((p[0] == 'i' || p[0] == 'I') && (p[1] == 'n' || p[1] == 'N') && (p[2] == 'f' || p[2] == 'F')) {
    p += 3;
    if ((p[0] == 'i' || p[0] == 'I') && (p[1] == 'n' || p[1] == 'N') && (p[2] == 'i' || p[2] == 'I') &&
        (p[3] == 't' || p[3] == 'T') && (p[4] == 'y' || p[4] == 'Y')) {
      p += 5;
    }
    *out = negative ? -__builtin_inf() : __builtin_inf();
    return p;
  }
  if ((p[0] == 'n' || p[0] == 'N') && (p[1] == 'a' || p[1] == 'A') && (p[2] == 'n' || p[2] == 'N')) {
    p += 3;
    *out = negative ? -__builtin_nan("") : __builtin_nan("");
    return p;
  }
  return NULL;
}

static double strtod_impl(const char* text, char** end) {
  const char* p = text;
  while (isspace((unsigned char)*p)) ++p;
  int negative = 0;
  if (*p == '+' || *p == '-') {
    negative = *p == '-';
    ++p;
  }
  double special = 0.0;
  const char* specialEnd = parse_inf_nan(p, &special);
  if (specialEnd != NULL) {
    if (end) *end = (char*)specialEnd;
    return special;
  }
  if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
    p += 2;
    double value = 0.0;
    int digits = 0;
    while (isxdigit((unsigned char)*p)) {
      const int digit = isdigit((unsigned char)*p) ? *p - '0' : (tolower((unsigned char)*p) - 'a' + 10);
      value = value * 16.0 + (double)digit;
      ++p;
      ++digits;
    }
    if (*p == '.') {
      ++p;
      double scale = 1.0 / 16.0;
      while (isxdigit((unsigned char)*p)) {
        const int digit = isdigit((unsigned char)*p) ? *p - '0' : (tolower((unsigned char)*p) - 'a' + 10);
        value += (double)digit * scale;
        scale /= 16.0;
        ++p;
        ++digits;
      }
    }
    if (digits == 0) {
      if (end) *end = (char*)text;
      return 0.0;
    }
    if (*p == 'p' || *p == 'P') {
      ++p;
      int expSign = 1;
      if (*p == '+' || *p == '-') {
        if (*p == '-') expSign = -1;
        ++p;
      }
      int exponent = 0;
      while (isdigit((unsigned char)*p)) {
        if (exponent < 100000) exponent = exponent * 10 + (*p - '0');
        ++p;
      }
      value = ldexp(value, expSign * exponent);
    }
    if (end) *end = (char*)p;
    return negative ? -value : value;
  }

  uint64_t mantissa = 0;
  int significantDigits = 0;
  int decimalExponent = 0;
  int sawDigit = 0;
  int sawDot = 0;
  while (*p != '\0') {
    if (isdigit((unsigned char)*p)) {
      sawDigit = 1;
      const int digit = *p - '0';
      if (significantDigits < 19) {
        mantissa = mantissa * 10u + (uint64_t)digit;
        ++significantDigits;
        if (sawDot) --decimalExponent;
      } else if (!sawDot) {
        ++decimalExponent;
      }
      ++p;
    } else if (*p == '.' && !sawDot) {
      sawDot = 1;
      ++p;
    } else {
      break;
    }
  }
  if (!sawDigit) {
    if (end) *end = (char*)text;
    return 0.0;
  }
  if (*p == 'e' || *p == 'E') {
    const char* expStart = p + 1;
    int expSign = 1;
    if (*expStart == '+' || *expStart == '-') {
      if (*expStart == '-') expSign = -1;
      ++expStart;
    }
    if (isdigit((unsigned char)*expStart)) {
      int exponent = 0;
      while (isdigit((unsigned char)*expStart)) {
        if (exponent < 100000) exponent = exponent * 10 + (*expStart - '0');
        ++expStart;
      }
      decimalExponent += expSign * exponent;
      p = expStart;
    }
  }
  double value = (double)mantissa;
  int e = decimalExponent;
  if (e > 309) {
    value = __builtin_inf();
  } else if (e < -325) {
    value = 0.0;
  } else {
    while (e > 22) {
      value *= 1e22;
      e -= 22;
    }
    while (e < -22) {
      value *= 1e-22;
      e += 22;
    }
    value *= power10(e);
  }
  if (negative) value = -value;
  if (end) *end = (char*)p;
  return value;
}

double strtod(const char* text, char** end) { return strtod_impl(text, end); }
double cp_app_strtod(const char* text, char** end) { return strtod_impl(text, end); }

static const char* parse_integer(const char* text, int base, int isSigned, unsigned long long* outMagnitude,
                                 int* outNegative, int* outOverflow, unsigned long long signedLimit,
                                 unsigned long long unsignedLimit) {
  const char* p = text;
  while (isspace((unsigned char)*p)) ++p;
  int negative = 0;
  if (*p == '+' || *p == '-') {
    negative = *p == '-';
    ++p;
  }
  int actualBase = base;
  int hadPrefix = 0;
  if (actualBase == 0) {
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
      actualBase = 16;
      p += 2;
      hadPrefix = 1;
    } else if (p[0] == '0') {
      actualBase = 8;
    } else {
      actualBase = 10;
    }
  } else if (actualBase == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
    p += 2;
    hadPrefix = 1;
  }
  const char* digitsStart = p;
  unsigned long long value = 0;
  int overflow = 0;
  const unsigned long long limit = isSigned ? (negative ? signedLimit + 1ULL : signedLimit) : unsignedLimit;
  while (*p != '\0') {
    const int c = (unsigned char)*p;
    int digit;
    if (c >= '0' && c <= '9')
      digit = c - '0';
    else if (c >= 'a' && c <= 'z')
      digit = c - 'a' + 10;
    else if (c >= 'A' && c <= 'Z')
      digit = c - 'A' + 10;
    else
      break;
    if (digit >= actualBase) break;
    if (value > (limit - (unsigned long long)digit) / (unsigned long long)actualBase) {
      overflow = 1;
      value = limit;
    } else {
      value = value * (unsigned long long)actualBase + (unsigned long long)digit;
    }
    ++p;
  }
  if (p == digitsStart && !(actualBase == 8 && p > text && p[-1] == '0')) {
    if (!hadPrefix) {
      *outMagnitude = 0;
      *outNegative = 0;
      *outOverflow = 0;
      return text;
    }
    // A bare "0x" has no digits after the prefix; the "0" itself is a valid
    // conversion in base 0/16 per the C library.
    *outMagnitude = 0;
    *outNegative = negative;
    *outOverflow = 0;
    return text + 1;
  }
  *outMagnitude = value;
  *outNegative = negative;
  *outOverflow = overflow;
  return p;
}

long strtol(const char* text, char** end, int base) {
  unsigned long long magnitude;
  int negative, overflow;
  const char* stop = parse_integer(text, base, 1, &magnitude, &negative, &overflow, (unsigned long long)LONG_MAX,
                                   (unsigned long long)ULONG_MAX);
  if (end) *end = (char*)stop;
  if (stop == text) return 0;
  if (overflow) return negative ? LONG_MIN : LONG_MAX;
  if (negative) {
    if (magnitude > (unsigned long long)LONG_MAX) return LONG_MIN;
    return -(long)magnitude;
  }
  if (magnitude > (unsigned long long)LONG_MAX) return LONG_MAX;
  return (long)magnitude;
}

long long strtoll(const char* text, char** end, int base) {
  unsigned long long magnitude;
  int negative, overflow;
  const char* stop =
      parse_integer(text, base, 1, &magnitude, &negative, &overflow, 9223372036854775807ULL, 18446744073709551615ULL);
  if (end) *end = (char*)stop;
  if (stop == text) return 0;
  if (overflow) return negative ? (-9223372036854775807LL - 1LL) : 9223372036854775807LL;
  if (negative) {
    if (magnitude >= 9223372036854775808ULL) return -9223372036854775807LL - 1LL;
    return -(long long)magnitude;
  }
  return (long long)magnitude;
}

unsigned long strtoul(const char* text, char** end, int base) {
  unsigned long long magnitude;
  int negative, overflow;
  const char* stop = parse_integer(text, base, 0, &magnitude, &negative, &overflow, 0, (unsigned long long)ULONG_MAX);
  if (end) *end = (char*)stop;
  if (stop == text) return 0;
  if (overflow) return ULONG_MAX;
  if (negative) return (unsigned long)(0UL - (unsigned long)magnitude);
  return (unsigned long)magnitude;
}

unsigned long long strtoull(const char* text, char** end, int base) {
  unsigned long long magnitude;
  int negative, overflow;
  const char* stop = parse_integer(text, base, 0, &magnitude, &negative, &overflow, 0, 18446744073709551615ULL);
  if (end) *end = (char*)stop;
  if (stop == text) return 0;
  if (overflow) return 18446744073709551615ULL;
  if (negative) return 0ULL - magnitude;
  return magnitude;
}

long cp_app_strtol(const char* text, char** end, int base) { return strtol(text, end, base); }
unsigned long cp_app_strtoul(const char* text, char** end, int base) { return strtoul(text, end, base); }

int atoi(const char* text) { return (int)strtol(text, NULL, 10); }
long atol(const char* text) { return strtol(text, NULL, 10); }
double atof(const char* text) { return strtod(text, NULL); }

int abs(int value) { return value < 0 ? -value : value; }
long labs(long value) { return value < 0 ? -value : value; }
long long llabs(long long value) { return value < 0 ? -value : value; }

// ---------------------------------------------------------------------------
// vsnprintf

typedef struct Output {
  char* buffer;
  size_t size;
  size_t count;
} Output;

static void out_char(Output* out, char value) {
  if (out->size > 0 && out->count + 1 < out->size) out->buffer[out->count] = value;
  ++out->count;
}

static void out_string(Output* out, const char* text, size_t length) {
  for (size_t i = 0; i < length; ++i) out_char(out, text[i]);
}

static void out_repeat(Output* out, char value, size_t count) {
  for (size_t i = 0; i < count; ++i) out_char(out, value);
}

static void out_padded(Output* out, const char* prefix, const char* body, size_t bodyLength, int width, int leftAlign,
                       int zeroPad) {
  const size_t prefixLength = strlen(prefix);
  const size_t totalLength = prefixLength + bodyLength;
  if (!leftAlign && !zeroPad && width > (int)totalLength) out_repeat(out, ' ', (size_t)width - totalLength);
  out_string(out, prefix, prefixLength);
  if (!leftAlign && zeroPad && width > (int)totalLength) out_repeat(out, '0', (size_t)width - totalLength);
  out_string(out, body, bodyLength);
  if (leftAlign && width > (int)totalLength) out_repeat(out, ' ', (size_t)width - totalLength);
}

static void format_integer(Output* out, unsigned long long value, int negative, int base, int upper, int precision,
                           int width, int flags, const char* prefixOverride) {
  // flags bits: 1='-' 2='+' 4=' ' 8='#' 16='0'
  char reversed[70];
  int length = 0;
  if (value == 0 && precision == 0) {
    length = 0;
  } else {
    do {
      const unsigned digit = (unsigned)(value % (unsigned long long)base);
      reversed[length++] = (char)(digit < 10 ? '0' + digit : (upper ? 'A' : 'a') + digit - 10);
      value /= (unsigned long long)base;
    } while (value != 0);
  }
  char digits[70];
  for (int i = 0; i < length; ++i) digits[i] = reversed[length - 1 - i];
  int digitCount = length;
  if (precision > digitCount) digitCount = precision;

  char prefix[4];
  int prefixLength = 0;
  if (negative) {
    prefix[prefixLength++] = '-';
  } else if (flags & 2) {
    prefix[prefixLength++] = '+';
  } else if (flags & 4) {
    prefix[prefixLength++] = ' ';
  }
  if (prefixOverride != NULL) {
    while (*prefixOverride && prefixLength < 3) prefix[prefixLength++] = *prefixOverride++;
  } else if ((flags & 8) && base == 16 && length > 0 && !(length == 1 && digits[0] == '0')) {
    prefix[prefixLength++] = '0';
    prefix[prefixLength++] = upper ? 'X' : 'x';
  } else if ((flags & 8) && base == 8) {
    if (length == 0 || digits[0] != '0') {
      if (precision <= length) prefix[prefixLength++] = '0';
    }
  }
  prefix[prefixLength] = '\0';

  char body[96];
  int bodyLength = 0;
  for (int i = 0; i < digitCount - length; ++i) body[bodyLength++] = '0';
  for (int i = 0; i < length; ++i) body[bodyLength++] = digits[i];
  const int leftAlign = (flags & 1) != 0;
  const int zeroPad = (flags & 16) != 0 && !leftAlign && precision < 0;
  out_padded(out, prefix, body, (size_t)bodyLength, width, leftAlign, zeroPad);
}

static void format_float(Output* out, double value, char conversion, int precision, int width, int flags) {
  if (precision < 0) precision = 6;
  if (precision > CP_MAX_PRECISION) precision = CP_MAX_PRECISION;
  const int leftAlign = (flags & 1) != 0;
  const int plusSign = (flags & 2) != 0;
  const int spaceSign = (flags & 4) != 0;
  const int alternate = (flags & 8) != 0;
  const int zeroPadFlag = (flags & 16) != 0 && !leftAlign;
  const int upper = conversion == 'F' || conversion == 'E' || conversion == 'G';
  char lowerConversion = (char)tolower((unsigned char)conversion);

  char prefix[3];
  int prefixLength = 0;
  uint64_t bits;
  memcpy(&bits, &value, sizeof(bits));
  if (bits & 0x8000000000000000ULL) {
    prefix[prefixLength++] = '-';
  } else if (plusSign) {
    prefix[prefixLength++] = '+';
  } else if (spaceSign) {
    prefix[prefixLength++] = ' ';
  }
  prefix[prefixLength] = '\0';

  const uint64_t exponentBits = (bits >> 52) & 0x7ff;
  const uint64_t fractionBits = bits & 0x000fffffffffffffULL;
  if (exponentBits == 0x7ff) {
    const char* text;
    if (fractionBits != 0) {
      text = upper ? "NAN" : "nan";
    } else {
      text = upper ? "INF" : "inf";
    }
    out_padded(out, prefix, text, strlen(text), width, leftAlign, 0);
    return;
  }

  char digits[CP_DEC_BUFFER];
  char body[CP_BODY_BUFFER];
  int bodyLength = 0;
  const int negativeZero = (bits & 0x8000000000000000ULL) != 0 && ((bits & 0x7fffffffffffffffULL) == 0);

  if (lowerConversion == 'f') {
    scaled_integer_digits(value, precision, digits);
    const int length = (int)strlen(digits);
    if (precision == 0) {
      for (int i = 0; i < length && bodyLength < CP_BODY_BUFFER - 1; ++i) body[bodyLength++] = digits[i];
      if (alternate && bodyLength < CP_BODY_BUFFER - 1) body[bodyLength++] = '.';
    } else if (length <= precision) {
      body[bodyLength++] = '0';
      body[bodyLength++] = '.';
      for (int i = 0; i < precision - length; ++i) body[bodyLength++] = '0';
      for (int i = 0; i < length; ++i) body[bodyLength++] = digits[i];
    } else {
      const int integerLength = length - precision;
      for (int i = 0; i < integerLength; ++i) body[bodyLength++] = digits[i];
      body[bodyLength++] = '.';
      for (int i = integerLength; i < length; ++i) body[bodyLength++] = digits[i];
    }
    (void)negativeZero;
  } else if (lowerConversion == 'e' || lowerConversion == 'g') {
    const int sig = lowerConversion == 'g' ? (precision == 0 ? 1 : precision) : precision + 1;
    double ax = value < 0.0 ? -value : value;
    int exponent = 0;
    if (ax != 0.0) {
      int binaryExponent = 0;
      (void)__builtin_frexp(ax, &binaryExponent);
      // floor(log10(ax)) estimate, adjusted exactly with powers of ten.
      exponent = (int)((double)(binaryExponent - 1) * 0.30102999566398119521);
      while (ax >= power10(exponent + 1)) ++exponent;
      while (ax < power10(exponent)) --exponent;
    }
    int scale = -exponent + sig + 10;
    if (scale < 0) scale = 0;
    if (ax == 0.0) {
      exponent = 0;
      scale = sig + 10;
    }
    scaled_integer_digits(ax, scale, digits);
    int totalDigits = (int)strlen(digits);
    if (ax == 0.0) {
      // scaled_integer_digits(0) yields "0"; synthesize zeros below.
      totalDigits = 1;
    }
    int actualExponent = totalDigits - 1 - scale;
    if (ax == 0.0) actualExponent = 0;
    // Round the decimal digit string to sig significant digits (round-half-even).
    if (totalDigits > sig) {
      const char next = digits[sig];
      int roundUp = 0;
      if (next > '5') {
        roundUp = 1;
      } else if (next == '5') {
        int restNonZero = 0;
        for (int i = sig + 1; i < totalDigits; ++i) {
          if (digits[i] != '0') {
            restNonZero = 1;
            break;
          }
        }
        if (restNonZero || ((digits[sig - 1] - '0') & 1)) roundUp = 1;
      }
      digits[sig] = '\0';
      totalDigits = sig;
      if (roundUp) {
        int carry = 1;
        for (int i = sig - 1; i >= 0 && carry; --i) {
          int digit = (digits[i] - '0') + carry;
          if (digit >= 10) {
            digits[i] = '0';
            carry = 1;
          } else {
            digits[i] = (char)('0' + digit);
            carry = 0;
          }
        }
        if (carry) {
          digits[0] = '1';
          for (int i = 1; i < sig; ++i) digits[i] = '0';
          digits[sig] = '\0';
          ++actualExponent;
        }
      }
    }
    while ((int)strlen(digits) < sig) {
      const int current = (int)strlen(digits);
      digits[current] = '0';
      digits[current + 1] = '\0';
    }
    if (lowerConversion == 'g') {
      const int useExponent = actualExponent < -4 || actualExponent >= sig;
      if (useExponent) {
        body[bodyLength++] = digits[0];
        if (sig > 1 || alternate) {
          body[bodyLength++] = '.';
          for (int i = 1; i < sig; ++i) body[bodyLength++] = digits[i];
        }
        int end = bodyLength;
        if (!alternate) {
          while (end > 0 && body[end - 1] == '0') --end;
          if (end > 0 && body[end - 1] == '.') --end;
          bodyLength = end;
        }
        body[bodyLength++] = upper ? 'E' : 'e';
        int exp = actualExponent;
        body[bodyLength++] = exp < 0 ? '-' : '+';
        if (exp < 0) exp = -exp;
        char expDigits[8];
        int expLength = 0;
        do {
          expDigits[expLength++] = (char)('0' + exp % 10);
          exp /= 10;
        } while (exp != 0);
        if (expLength < 2) expDigits[expLength++] = '0';
        while (expLength > 0) body[bodyLength++] = expDigits[--expLength];
      } else {
        if (actualExponent >= 0) {
          const int integerDigits = actualExponent + 1;
          for (int i = 0; i < integerDigits; ++i) {
            body[bodyLength++] = i < sig ? digits[i] : '0';
          }
          if (integerDigits < sig || alternate) {
            body[bodyLength++] = '.';
            for (int i = integerDigits; i < sig; ++i) body[bodyLength++] = digits[i];
            if (integerDigits >= sig && alternate) {
              // keep dot only
            }
          }
        } else {
          body[bodyLength++] = '0';
          body[bodyLength++] = '.';
          for (int i = 0; i < -actualExponent - 1; ++i) body[bodyLength++] = '0';
          for (int i = 0; i < sig; ++i) body[bodyLength++] = digits[i];
        }
        int end = bodyLength;
        if (!alternate) {
          while (end > 0 && body[end - 1] == '0') --end;
          if (end > 0 && body[end - 1] == '.') --end;
          bodyLength = end;
        }
      }
    } else {
      body[bodyLength++] = digits[0];
      if (precision > 0 || alternate) {
        body[bodyLength++] = '.';
        for (int i = 0; i < precision; ++i) {
          body[bodyLength++] = i + 1 < sig ? digits[i + 1] : '0';
        }
      }
      body[bodyLength++] = upper ? 'E' : 'e';
      int exp = actualExponent;
      body[bodyLength++] = exp < 0 ? '-' : '+';
      if (exp < 0) exp = -exp;
      char expDigits[8];
      int expLength = 0;
      do {
        expDigits[expLength++] = (char)('0' + exp % 10);
        exp /= 10;
      } while (exp != 0);
      if (expLength < 2) expDigits[expLength++] = '0';
      while (expLength > 0) body[bodyLength++] = expDigits[--expLength];
    }
  } else {
    body[bodyLength++] = '?';
  }
  body[bodyLength] = '\0';
  out_padded(out, prefix, body, (size_t)bodyLength, width, leftAlign, zeroPadFlag);
}

int vsnprintf(char* buffer, size_t size, const char* format, va_list args) {
  Output out;
  out.buffer = buffer;
  out.size = size;
  out.count = 0;
  const char* p = format;
  while (*p != '\0') {
    if (*p != '%') {
      out_char(&out, *p++);
      continue;
    }
    ++p;
    if (*p == '%') {
      out_char(&out, '%');
      ++p;
      continue;
    }
    int flags = 0;
    for (;;) {
      if (*p == '-')
        flags |= 1;
      else if (*p == '+')
        flags |= 2;
      else if (*p == ' ')
        flags |= 4;
      else if (*p == '#')
        flags |= 8;
      else if (*p == '0')
        flags |= 16;
      else
        break;
      ++p;
    }
    int width = 0;
    if (*p == '*') {
      width = va_arg(args, int);
      if (width < 0) {
        flags |= 1;
        width = -width;
      }
      ++p;
    } else {
      while (isdigit((unsigned char)*p)) width = width * 10 + (*p++ - '0');
    }
    int precision = -1;
    if (*p == '.') {
      ++p;
      precision = 0;
      if (*p == '*') {
        precision = va_arg(args, int);
        if (precision < 0) precision = -1;
        ++p;
      } else {
        while (isdigit((unsigned char)*p)) precision = precision * 10 + (*p++ - '0');
      }
      if (precision > CP_MAX_PRECISION) precision = CP_MAX_PRECISION;
    }
    int lengthModifier = 0;  // 0 default, 1 l, 2 ll, 3 h, 4 hh, 5 z, 6 j, 7 t
    if (*p == 'l') {
      ++p;
      if (*p == 'l') {
        ++p;
        lengthModifier = 2;
      } else {
        lengthModifier = 1;
      }
    } else if (*p == 'h') {
      ++p;
      if (*p == 'h') {
        ++p;
        lengthModifier = 4;
      } else {
        lengthModifier = 3;
      }
    } else if (*p == 'z') {
      ++p;
      lengthModifier = 5;
    } else if (*p == 'j') {
      ++p;
      lengthModifier = 6;
    } else if (*p == 't') {
      ++p;
      lengthModifier = 7;
    }
    const char conversion = *p++;
    if (conversion == '\0') break;
    switch (conversion) {
      case 'd':
      case 'i': {
        long long signedValue;
        if (lengthModifier == 2)
          signedValue = va_arg(args, long long);
        else if (lengthModifier == 1)
          signedValue = va_arg(args, long);
        else if (lengthModifier == 5)
          signedValue = va_arg(args, ptrdiff_t);
        else if (lengthModifier == 6)
          signedValue = va_arg(args, intmax_t);
        else if (lengthModifier == 7)
          signedValue = va_arg(args, ptrdiff_t);
        else
          signedValue = va_arg(args, int);
        if (lengthModifier == 3) signedValue = (short)signedValue;
        if (lengthModifier == 4) signedValue = (signed char)signedValue;
        const int negative = signedValue < 0;
        const unsigned long long magnitude =
            negative ? (0ULL - (unsigned long long)signedValue) : (unsigned long long)signedValue;
        format_integer(&out, magnitude, negative, 10, 0, precision, width, flags, NULL);
        break;
      }
      case 'u':
      case 'o':
      case 'x':
      case 'X': {
        unsigned long long unsignedValue;
        if (lengthModifier == 2)
          unsignedValue = va_arg(args, unsigned long long);
        else if (lengthModifier == 1)
          unsignedValue = va_arg(args, unsigned long);
        else if (lengthModifier == 5)
          unsignedValue = va_arg(args, size_t);
        else if (lengthModifier == 6)
          unsignedValue = va_arg(args, uintmax_t);
        else if (lengthModifier == 7)
          unsignedValue = va_arg(args, size_t);
        else
          unsignedValue = va_arg(args, unsigned int);
        if (lengthModifier == 3) unsignedValue = (unsigned short)unsignedValue;
        if (lengthModifier == 4) unsignedValue = (unsigned char)unsignedValue;
        const int base = conversion == 'o' ? 8 : (conversion == 'u' ? 10 : 16);
        format_integer(&out, unsignedValue, 0, base, conversion == 'X', precision, width, flags, NULL);
        break;
      }
      case 'c': {
        const char value = (char)va_arg(args, int);
        out_padded(&out, "", &value, 1, width, (flags & 1) != 0, 0);
        break;
      }
      case 's': {
        const char* text = va_arg(args, const char*);
        if (text == NULL) text = "(null)";
        size_t length = strlen(text);
        if (precision >= 0 && length > (size_t)precision) length = (size_t)precision;
        out_padded(&out, "", text, length, width, (flags & 1) != 0, 0);
        break;
      }
      case 'f':
      case 'F':
      case 'e':
      case 'E':
      case 'g':
      case 'G': {
        const double value = va_arg(args, double);
        format_float(&out, value, conversion, precision, width, flags);
        break;
      }
      case 'p': {
        const uintptr_t pointer = (uintptr_t)va_arg(args, void*);
        char prefix[3] = {'0', 'x', '\0'};
        format_integer(&out, (unsigned long long)pointer, 0, 16, 0, precision, width, flags | 8,
                       pointer == 0 ? "0x" : NULL);
        (void)prefix;
        break;
      }
      case 'n': {
        int* countPointer = va_arg(args, int*);
        if (countPointer) *countPointer = (int)out.count;
        break;
      }
      default:
        out_char(&out, '%');
        out_char(&out, conversion);
        break;
    }
  }
  if (out.size > 0) {
    const size_t writeIndex = out.count < out.size - 1 ? out.count : out.size - 1;
    out.buffer[writeIndex] = '\0';
  }
  return (int)out.count;
}

int snprintf(char* buffer, size_t size, const char* format, ...) {
  va_list args;
  va_start(args, format);
  const int result = vsnprintf(buffer, size, format, args);
  va_end(args);
  return result;
}

int cp_app_vsnprintf(char* buffer, size_t size, const char* format, va_list args) {
  return vsnprintf(buffer, size, format, args);
}
int cp_app_snprintf(char* buffer, size_t size, const char* format, ...) {
  va_list args;
  va_start(args, format);
  const int result = vsnprintf(buffer, size, format, args);
  va_end(args);
  return result;
}

int vsprintf(char* buffer, const char* format, va_list args) { return vsnprintf(buffer, (size_t)-1, format, args); }
int sprintf(char* buffer, const char* format, ...) {
  va_list args;
  va_start(args, format);
  const int result = vsnprintf(buffer, (size_t)-1, format, args);
  va_end(args);
  return result;
}

// ---------------------------------------------------------------------------
// sscanf

typedef struct Input {
  const char* cursor;
  int consumed;
} Input;

static int input_peek(const Input* in) { return (unsigned char)*in->cursor; }
static int input_get(Input* in) {
  const unsigned char c = (unsigned char)*in->cursor;
  if (c != 0) {
    ++in->cursor;
    ++in->consumed;
  }
  return c;
}
static void input_skip_space(Input* in) {
  while (isspace((unsigned char)*in->cursor)) {
    ++in->cursor;
    ++in->consumed;
  }
}

int vsscanf(const char* input, const char* format, va_list args) {
  Input in;
  in.cursor = input;
  in.consumed = 0;
  const char* p = format;
  int assignments = 0;
  while (*p != '\0') {
    if (isspace((unsigned char)*p)) {
      while (isspace((unsigned char)*p)) ++p;
      input_skip_space(&in);
      continue;
    }
    if (*p != '%') {
      if (input_peek(&in) != (unsigned char)*p) return assignments;
      input_get(&in);
      ++p;
      continue;
    }
    ++p;
    if (*p == '%') {
      if (input_peek(&in) != '%') return assignments;
      input_get(&in);
      ++p;
      continue;
    }
    int suppress = 0;
    if (*p == '*') {
      suppress = 1;
      ++p;
    }
    int width = 0;
    while (isdigit((unsigned char)*p)) width = width * 10 + (*p++ - '0');
    int lengthModifier = 0;
    if (*p == 'l') {
      ++p;
      if (*p == 'l') {
        ++p;
        lengthModifier = 2;
      } else {
        lengthModifier = 1;
      }
    } else if (*p == 'h') {
      ++p;
      if (*p == 'h') {
        ++p;
        lengthModifier = 4;
      } else {
        lengthModifier = 3;
      }
    } else if (*p == 'z') {
      ++p;
      lengthModifier = 5;
    }
    const char conversion = *p++;
    if (conversion == '\0') break;
    if (conversion != 'c' && conversion != '[' && conversion != 'n') input_skip_space(&in);
    if (conversion == 'n') {
      if (!suppress) {
        int* target = va_arg(args, int*);
        if (target) *target = in.consumed;
      }
      continue;
    }
    if (input_peek(&in) == '\0') {
      return assignments == 0 ? -1 : assignments;
    }
    if (conversion == 'd' || conversion == 'i' || conversion == 'u' || conversion == 'x' || conversion == 'X' ||
        conversion == 'o') {
      const char* start = in.cursor;
      int maxChars = width > 0 ? width : 1000000;
      int base = conversion == 'i' ? 0 : (conversion == 'x' || conversion == 'X' ? 16 : (conversion == 'o' ? 8 : 10));
      int sign = 1;
      const char* q = start;
      int used = 0;
      if (used < maxChars && (*q == '+' || *q == '-')) {
        if (*q == '-') sign = -1;
        ++q;
        ++used;
      }
      if (used < maxChars && base == 0) {
        if (*q == '0' && used + 1 < maxChars && (q[1] == 'x' || q[1] == 'X')) {
          base = 16;
          q += 2;
          used += 2;
        } else if (*q == '0') {
          base = 8;
        } else {
          base = 10;
        }
      } else if (base == 16 && *q == '0' && used + 1 < maxChars && (q[1] == 'x' || q[1] == 'X')) {
        q += 2;
        used += 2;
      }
      unsigned long long value = 0;
      int digits = 0;
      while (*q != '\0' && used < maxChars) {
        const int c = (unsigned char)*q;
        int digit;
        if (c >= '0' && c <= '9')
          digit = c - '0';
        else if (c >= 'a' && c <= 'z')
          digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'Z')
          digit = c - 'A' + 10;
        else
          break;
        if (digit >= base) break;
        if (value <= 18446744073709551615ULL / (unsigned long long)base) {
          value = value * (unsigned long long)base + (unsigned long long)digit;
        }
        ++digits;
        ++q;
        ++used;
      }
      if (digits == 0) return assignments;
      in.cursor = q;
      in.consumed += (int)(q - start);
      if (!suppress) {
        if (conversion == 'd' || conversion == 'i') {
          long long signedValue = sign < 0 ? -(long long)value : (long long)value;
          if (lengthModifier == 2)
            *va_arg(args, long long*) = signedValue;
          else if (lengthModifier == 1)
            *va_arg(args, long*) = (long)signedValue;
          else if (lengthModifier == 5)
            *va_arg(args, ptrdiff_t*) = (ptrdiff_t)signedValue;
          else if (lengthModifier == 3)
            *va_arg(args, short*) = (short)signedValue;
          else if (lengthModifier == 4)
            *va_arg(args, signed char*) = (signed char)signedValue;
          else
            *va_arg(args, int*) = (int)signedValue;
        } else {
          unsigned long long adjusted = sign < 0 ? (0ULL - value) : value;
          if (lengthModifier == 2)
            *va_arg(args, unsigned long long*) = adjusted;
          else if (lengthModifier == 1)
            *va_arg(args, unsigned long*) = (unsigned long)adjusted;
          else if (lengthModifier == 5)
            *va_arg(args, size_t*) = (size_t)adjusted;
          else if (lengthModifier == 3)
            *va_arg(args, unsigned short*) = (unsigned short)adjusted;
          else if (lengthModifier == 4)
            *va_arg(args, unsigned char*) = (unsigned char)adjusted;
          else
            *va_arg(args, unsigned int*) = (unsigned int)adjusted;
        }
        ++assignments;
      }
      continue;
    }
    if (conversion == 'f' || conversion == 'e' || conversion == 'E' || conversion == 'g' || conversion == 'G' ||
        conversion == 'a' || conversion == 'A') {
      char token[128];
      const char* start = in.cursor;
      int maxChars = width > 0 ? width : (int)sizeof(token) - 1;
      if (maxChars > (int)sizeof(token) - 1) maxChars = (int)sizeof(token) - 1;
      int copied = 0;
      while (copied < maxChars && in.cursor[copied] != '\0' && !isspace((unsigned char)in.cursor[copied])) ++copied;
      // Trim at the longest prefix strtod can consume.
      memcpy(token, start, (size_t)copied);
      token[copied] = '\0';
      char* parseEnd = NULL;
      const double value = strtod(token, &parseEnd);
      if (parseEnd == token) return assignments;
      const int consumed = (int)(parseEnd - token);
      in.cursor = start + consumed;
      in.consumed += consumed;
      if (!suppress) {
        if (lengthModifier == 1) {
          *va_arg(args, double*) = value;
        } else {
          *va_arg(args, float*) = (float)value;
        }
        ++assignments;
      }
      continue;
    }
    if (conversion == 's') {
      const char* start = in.cursor;
      int maxChars = width > 0 ? width : 1000000;
      int used = 0;
      while (*in.cursor != '\0' && used < maxChars && !isspace((unsigned char)*in.cursor)) {
        ++in.cursor;
        ++used;
      }
      if (used == 0) return assignments;
      in.consumed += used;
      if (!suppress) {
        char* target = va_arg(args, char*);
        memcpy(target, start, (size_t)used);
        target[used] = '\0';
        ++assignments;
      }
      continue;
    }
    if (conversion == 'c') {
      const int count = width > 0 ? width : 1;
      const char* start = in.cursor;
      int used = 0;
      while (used < count && *in.cursor != '\0') {
        ++in.cursor;
        ++used;
      }
      if (used < count) return assignments;
      in.consumed += used;
      if (!suppress) {
        char* target = va_arg(args, char*);
        memcpy(target, start, (size_t)used);
        ++assignments;
      }
      continue;
    }
    if (conversion == '[') {
      int negate = 0;
      if (*p == '^') {
        negate = 1;
        ++p;
      }
      unsigned char set[256];
      memset(set, 0, sizeof(set));
      if (*p == ']') {
        set[(unsigned char)']'] = 1;
        ++p;
      }
      while (*p != '\0' && *p != ']') {
        if (*p == '-' && p[1] != '\0' && p[1] != ']') {
          const unsigned char low = (unsigned char)p[-1];
          const unsigned char high = (unsigned char)p[1];
          for (int c = low; c <= high; ++c) set[c] = 1;
          p += 2;
        } else {
          set[(unsigned char)*p] = 1;
          ++p;
        }
      }
      if (*p == ']') ++p;
      const char* start = in.cursor;
      int maxChars = width > 0 ? width : 1000000;
      int used = 0;
      while (*in.cursor != '\0' && used < maxChars) {
        const int c = (unsigned char)*in.cursor;
        const int matched = set[c] != 0;
        if (negate ? matched : !matched) break;
        ++in.cursor;
        ++used;
      }
      if (used == 0) return assignments;
      in.consumed += used;
      if (!suppress) {
        char* target = va_arg(args, char*);
        memcpy(target, start, (size_t)used);
        target[used] = '\0';
        ++assignments;
      }
      continue;
    }
    // Unsupported conversion: stop matching.
    return assignments;
  }
  return assignments;
}

int sscanf(const char* input, const char* format, ...) {
  va_list args;
  va_start(args, format);
  const int result = vsscanf(input, format, args);
  va_end(args);
  return result;
}

int cp_app_vsscanf(const char* input, const char* format, va_list args) { return vsscanf(input, format, args); }
int cp_app_sscanf(const char* input, const char* format, ...) {
  va_list args;
  va_start(args, format);
  const int result = vsscanf(input, format, args);
  va_end(args);
  return result;
}

long long cp_app_strtoll(const char* text, char** end, int base) { return strtoll(text, end, base); }
unsigned long long cp_app_strtoull(const char* text, char** end, int base) { return strtoull(text, end, base); }
