#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/cp_app_support.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

extern "C" {
int cp_app_snprintf(char* out, size_t size, const char* format, ...);
int cp_app_sscanf(const char* input, const char* format, ...);
double cp_app_strtod(const char* text, char** end);
long cp_app_strtol(const char* text, char** end, int base);
unsigned long cp_app_strtoul(const char* text, char** end, int base);
long long cp_app_strtoll(const char* text, char** end, int base);
unsigned long long cp_app_strtoull(const char* text, char** end, int base);

#define CP_DECL_MATH(name) double cp_app_##name(double x);
CP_DECL_MATH(fabs)
CP_DECL_MATH(floor)
CP_DECL_MATH(ceil)
CP_DECL_MATH(trunc)
CP_DECL_MATH(round)
CP_DECL_MATH(sqrt)
CP_DECL_MATH(cbrt)
CP_DECL_MATH(exp)
CP_DECL_MATH(log)
CP_DECL_MATH(log10)
CP_DECL_MATH(log2)
CP_DECL_MATH(sin)
CP_DECL_MATH(cos)
CP_DECL_MATH(tan)
CP_DECL_MATH(asin)
CP_DECL_MATH(acos)
CP_DECL_MATH(atan)
CP_DECL_MATH(sinh)
CP_DECL_MATH(cosh)
CP_DECL_MATH(tanh)
CP_DECL_MATH(asinh)
CP_DECL_MATH(acosh)
CP_DECL_MATH(atanh)
CP_DECL_MATH(erf)
CP_DECL_MATH(erfc)
CP_DECL_MATH(lgamma)
CP_DECL_MATH(tgamma)
#undef CP_DECL_MATH
double cp_app_fmod(double x, double y);
double cp_app_pow(double x, double y);
double cp_app_atan2(double y, double x);
double cp_app_hypot(double x, double y);
double cp_app_fmax(double x, double y);
double cp_app_fmin(double x, double y);
double cp_app_ldexp(double x, int e);
double cp_app_frexp(double x, int* e);
long cp_app_lround(double x);
long long cp_app_llround(double x);
}

namespace {

uint32_t gFakeMillis = 0;
uint64_t gFakeUptimeUs = 0;
int gDisplayCalls = 0;
uint32_t gLastRefreshMode = 0;
int gLogCalls = 0;
uint32_t gLastLogLevel = 0;
std::string gLastLogTag;
std::string gLastLogMessage;
cp_input_snapshot_t gFakeInput{};
int gInputPolls = 0;

template <typename... Args>
std::string sysFormat(const char* format, Args... args) {
  char buffer[1024];
  const int written = std::snprintf(buffer, sizeof(buffer), format, args...);
  if (written < 0) return "<error>";
  return std::string(buffer);
}

template <typename... Args>
std::string appFormat(const char* format, Args... args) {
  char buffer[1024];
  const int written = cp_app_snprintf(buffer, sizeof(buffer), format, args...);
  if (written < 0) return "<error>";
  return std::string(buffer);
}

void expectClose(const char* label, double actual, double expected, double tolerance = 1e-10) {
  if (std::isnan(expected)) {
    EXPECT_TRUE(std::isnan(actual)) << label << " expected NaN, got " << actual;
    return;
  }
  if (std::isinf(expected)) {
    EXPECT_EQ(std::isinf(actual), true) << label << " expected inf, got " << actual;
    EXPECT_EQ(std::signbit(actual), std::signbit(expected)) << label;
    return;
  }
  const double scale = std::max(1.0, std::fabs(expected));
  EXPECT_LE(std::fabs(actual - expected), tolerance * scale)
      << label << " actual=" << actual << " expected=" << expected;
}

}  // namespace

extern "C" {
void* cp_malloc_psram(uint32_t bytes) { return std::malloc(bytes); }
void* cp_malloc_internal(uint32_t bytes) { return std::malloc(bytes); }
void cp_free(void* pointer) { std::free(pointer); }
uint32_t cp_millis(void) { return gFakeMillis; }
uint64_t cp_uptime_us(void) { return gFakeUptimeUs; }
void cp_display(uint32_t mode) {
  ++gDisplayCalls;
  gLastRefreshMode = mode;
}
void cp_log(uint32_t level, const char* tag, const char* message) {
  ++gLogCalls;
  gLastLogLevel = level;
  gLastLogTag = tag != nullptr ? tag : "";
  gLastLogMessage = message != nullptr ? message : "";
}
void cp_input_poll(cp_input_snapshot_t* snapshot) {
  ++gInputPolls;
  if (snapshot != nullptr) *snapshot = gFakeInput;
}
void cp_delay_ms(uint32_t) {}
void cp_request_exit(int32_t) {}
int cp_exit_requested(void) { return 0; }
}

TEST(AppSdkRuntime, FormatsIntegersStringsAndWidthsLikeLibc) {
  const std::vector<std::string> formats = {
      "%d",   "%+06d", "%-8d|", "% 5d", "%u",   "%x",    "%X",     "%#x",  "%#08x", "%o",
      "%#o",  "%llu",  "%lld",  "%llX", "%.5d", "%.0d",  "%08.4d", "%s",   "%8.3s", "%-8s|",
      "%.0s", "%c",    "%%",    "%5c",  "%*d",  "%-*d|", "%llx",   "%08x",
  };
  for (const auto& format : formats) {
    std::string expected;
    std::string actual;
    if (format == "%d") {
      expected = sysFormat(format.c_str(), -12345);
      actual = appFormat(format.c_str(), -12345);
    } else if (format == "%+06d") {
      expected = sysFormat(format.c_str(), 42);
      actual = appFormat(format.c_str(), 42);
    } else if (format == "%-8d|") {
      expected = sysFormat(format.c_str(), -42);
      actual = appFormat(format.c_str(), -42);
    } else if (format == "% 5d") {
      expected = sysFormat(format.c_str(), 12);
      actual = appFormat(format.c_str(), 12);
    } else if (format == "%u") {
      expected = sysFormat(format.c_str(), 4294967295u);
      actual = appFormat(format.c_str(), 4294967295u);
    } else if (format == "%x" || format == "%X") {
      expected = sysFormat(format.c_str(), 0xabcdef12u);
      actual = appFormat(format.c_str(), 0xabcdef12u);
    } else if (format == "%#x" || format == "%#08x" || format == "%08x") {
      expected = sysFormat(format.c_str(), 0xbeefu);
      actual = appFormat(format.c_str(), 0xbeefu);
    } else if (format == "%o" || format == "%#o") {
      expected = sysFormat(format.c_str(), 0755u);
      actual = appFormat(format.c_str(), 0755u);
    } else if (format == "%llu") {
      expected = sysFormat(format.c_str(), 18446744073709551615ull);
      actual = appFormat(format.c_str(), 18446744073709551615ull);
    } else if (format == "%lld") {
      expected = sysFormat(format.c_str(), -9223372036854775807LL - 1LL);
      actual = appFormat(format.c_str(), -9223372036854775807LL - 1LL);
    } else if (format == "%llX") {
      expected = sysFormat(format.c_str(), 0x123456789abcdef0ull);
      actual = appFormat(format.c_str(), 0x123456789abcdef0ull);
    } else if (format == "%llx") {
      expected = sysFormat(format.c_str(), 0xfedcba9876543210ull);
      actual = appFormat(format.c_str(), 0xfedcba9876543210ull);
    } else if (format == "%.5d" || format == "%.0d" || format == "%08.4d") {
      expected = sysFormat(format.c_str(), 42);
      actual = appFormat(format.c_str(), 42);
    } else if (format == "%s" || format == "%8.3s" || format == "%-8s|" || format == "%.0s") {
      expected = sysFormat(format.c_str(), "abcdef");
      actual = appFormat(format.c_str(), "abcdef");
    } else if (format == "%c" || format == "%5c") {
      expected = sysFormat(format.c_str(), 'Z');
      actual = appFormat(format.c_str(), 'Z');
    } else if (format == "%%") {
      expected = sysFormat("%%");
      actual = appFormat("%%");
    } else if (format == "%*d") {
      expected = sysFormat(format.c_str(), 6, -7);
      actual = appFormat(format.c_str(), 6, -7);
    } else if (format == "%-*d|") {
      expected = sysFormat(format.c_str(), 6, -7);
      actual = appFormat(format.c_str(), 6, -7);
    }
    EXPECT_EQ(actual, expected) << "format=" << format;
  }
}

TEST(AppSdkRuntime, FormatsFloatsLikeLibc) {
  struct Case {
    const char* format;
    double value;
  };
  const double values[] = {0.0,  -0.0,  1.5,  -2.25, 0.000123,          123456.789, 2.5,  3.5,
                           -2.5, 1.005, 1e-7, 1e20,  3.141592653589793, 1e-300,     1e300};
  const char* formats[] = {"%f",   "%.0f", "%.2f", "%.6f", "%+.2f", "%-10.2f|", "%08.2f", "%e",   "%.3e",
                           "%.0e", "%E",   "%g",   "%.3g", "%G",    "%.6g",     "%.12g",  "%.17g"};
  for (const char* format : formats) {
    for (double value : values) {
      const std::string expected = sysFormat(format, value);
      const std::string actual = appFormat(format, value);
      EXPECT_EQ(actual, expected) << "format=" << format << " value=" << value;
    }
  }
  EXPECT_EQ(appFormat("%#.0f", 2.0), sysFormat("%#.0f", 2.0));
  EXPECT_EQ(appFormat("%.*f", 3, 1.23456), sysFormat("%.*f", 3, 1.23456));
  EXPECT_EQ(appFormat("%.*e", 4, 1.23456e-10), sysFormat("%.*e", 4, 1.23456e-10));
  EXPECT_EQ(appFormat("%.*g", 5, 1234.5678), sysFormat("%.*g", 5, 1234.5678));
  EXPECT_EQ(appFormat("%f", std::numeric_limits<double>::infinity()),
            sysFormat("%f", std::numeric_limits<double>::infinity()));
  EXPECT_EQ(appFormat("%f", -std::numeric_limits<double>::infinity()),
            sysFormat("%f", -std::numeric_limits<double>::infinity()));
  EXPECT_EQ(appFormat("%F", std::numeric_limits<double>::quiet_NaN()),
            sysFormat("%F", std::numeric_limits<double>::quiet_NaN()));
}

TEST(AppSdkRuntime, SnprintfTruncatesAndReturnsRequiredLength) {
  char small[5];
  const int written = cp_app_snprintf(small, sizeof(small), "hello %d", 42);
  EXPECT_EQ(written, 8);
  EXPECT_STREQ(small, "hell");
  char tiny[1];
  const int writtenTiny = cp_app_snprintf(tiny, sizeof(tiny), "abc");
  EXPECT_EQ(writtenTiny, 3);
  EXPECT_EQ(tiny[0], '\0');
  EXPECT_EQ(cp_app_snprintf(nullptr, 0, "%d", 1234), 4);
}

TEST(AppSdkRuntime, ParsesWithScanfLikeLibc) {
  {
    const char* input = "4 12 240 80 240 80";
    int a1, a2, a3, a4, a5, a6;
    int b1, b2, b3, b4, b5, b6;
    const int ra = std::sscanf(input, "%d %d %d %d %d %d", &a1, &a2, &a3, &a4, &a5, &a6);
    const int rb = cp_app_sscanf(input, "%d %d %d %d %d %d", &b1, &b2, &b3, &b4, &b5, &b6);
    EXPECT_EQ(rb, ra);
    EXPECT_EQ(b1, a1);
    EXPECT_EQ(b2, a2);
    EXPECT_EQ(b3, a3);
    EXPECT_EQ(b4, a4);
    EXPECT_EQ(b5, a5);
    EXPECT_EQ(b6, a6);
  }
  {
    const char* input = "4 12 240 80 240 80 1 2 3 4 5 6 7";
    int a[7] = {}, b[7] = {};
    const int ra = std::sscanf(input, "%*d %*d %*lf %*lf %*lf %*lf %d %d %d %d %d %d %d", &a[0], &a[1], &a[2], &a[3],
                               &a[4], &a[5], &a[6]);
    const int rb = cp_app_sscanf(input, "%*d %*d %*lf %*lf %*lf %*lf %d %d %d %d %d %d %d", &b[0], &b[1], &b[2], &b[3],
                                 &b[4], &b[5], &b[6]);
    EXPECT_EQ(rb, ra);
    for (int i = 0; i < 7; ++i) EXPECT_EQ(b[i], a[i]) << i;
  }
  {
    const char* input = "hello 0x1f -12 3.5e2 world";
    char as[32] = {}, bs[32] = {};
    unsigned ax = 0, bx = 0;
    int ai = 0, bi = 0;
    double ad = 0, bd = 0;
    char ac[32] = {}, bc[32] = {};
    const int ra = std::sscanf(input, "%s %x %d %lf %s", as, &ax, &ai, &ad, ac);
    const int rb = cp_app_sscanf(input, "%s %x %d %lf %s", bs, &bx, &bi, &bd, bc);
    EXPECT_EQ(rb, ra);
    EXPECT_STREQ(bs, as);
    EXPECT_EQ(bx, ax);
    EXPECT_EQ(bi, ai);
    EXPECT_EQ(bd, ad);
    EXPECT_STREQ(bc, ac);
  }
  {
    const char* input = "foo:42";
    int an = -1, bn = -1;
    int ai = 0, bi = 0;
    char as[8] = {}, bs[8] = {};
    const int ra = std::sscanf(input, "%3s:%d%n", as, &ai, &an);
    const int rb = cp_app_sscanf(input, "%3s:%d%n", bs, &bi, &bn);
    EXPECT_EQ(rb, ra);
    EXPECT_STREQ(bs, as);
    EXPECT_EQ(bi, ai);
    EXPECT_EQ(bn, an);
  }
  {
    const char* input = "abc123xyz";
    char aa[16] = {}, ba[16] = {};
    const int ra = std::sscanf(input, "%[a-z]%*[0-9]%[a-z]", aa, aa + 8);
    const int rb = cp_app_sscanf(input, "%[a-z]%*[0-9]%[a-z]", ba, ba + 8);
    EXPECT_EQ(rb, ra);
    EXPECT_STREQ(ba, "abc");
    EXPECT_STREQ(ba + 8, "xyz");
  }
}

TEST(AppSdkRuntime, StrtoMatchesLibc) {
  const char* integerInputs[] = {"0", "123", "-456", "  +42xyz", "0x1f", "0755", "-0x10", "999999999999999999999"};
  const int bases[] = {10, 0, 16};
  for (const int base : bases) {
    for (const char* input : integerInputs) {
      char* aEnd = nullptr;
      char* bEnd = nullptr;
      const long a = std::strtol(input, &aEnd, base);
      const long b = cp_app_strtol(input, &bEnd, base);
      EXPECT_EQ(b, a) << "strtol input=" << input << " base=" << base;
      EXPECT_EQ(bEnd - input, aEnd - input) << "strtol end input=" << input << " base=" << base;
      char* cEnd = nullptr;
      char* dEnd = nullptr;
      const unsigned long c = std::strtoul(input, &cEnd, base);
      const unsigned long d = cp_app_strtoul(input, &dEnd, base);
      EXPECT_EQ(d, c) << "strtoul input=" << input << " base=" << base;
      EXPECT_EQ(dEnd - input, cEnd - input) << "strtoul end input=" << input << " base=" << base;
    }
  }
  const char* floatInputs[] = {"0",
                               "1.5",
                               "-2.5e-3",
                               "0.1",
                               "123456789.123456",
                               "1e309",
                               "-1e-400",
                               "3.141592653589793",
                               "  0.000123456789e4xyz"};
  for (const char* input : floatInputs) {
    char* aEnd = nullptr;
    char* bEnd = nullptr;
    const double a = std::strtod(input, &aEnd);
    const double b = cp_app_strtod(input, &bEnd);
    if (std::isfinite(a)) {
      expectClose(input, b, a, 1e-12);
    } else {
      EXPECT_EQ(std::isinf(b), std::isinf(a)) << input;
      if (std::isinf(a)) {
        EXPECT_EQ(std::signbit(b), std::signbit(a)) << input;
      }
    }
    EXPECT_EQ(bEnd - input, aEnd - input) << input;
  }
}

TEST(AppSdkRuntime, MathMatchesLibm) {
  const double unaryValues[] = {-4.0, -2.0, -1.0, -0.5, 0.0, 0.5, 1.0, 2.0, 4.0, 10.0};
  for (double x : unaryValues) {
    expectClose("sin", cp_app_sin(x), std::sin(x));
    expectClose("cos", cp_app_cos(x), std::cos(x));
    expectClose("tan", cp_app_tan(x), std::tan(x), 1e-9);
    expectClose("atan", cp_app_atan(x), std::atan(x));
    expectClose("sinh", cp_app_sinh(x), std::sinh(x), 1e-10);
    expectClose("cosh", cp_app_cosh(x), std::cosh(x), 1e-10);
    expectClose("tanh", cp_app_tanh(x), std::tanh(x));
    expectClose("asinh", cp_app_asinh(x), std::asinh(x));
    expectClose("exp", cp_app_exp(x), std::exp(x), 1e-11);
  }
  for (double x : {0.0, 0.25, 1.0, 2.0, 10.0, 100.0, 1e10}) {
    expectClose("sqrt", cp_app_sqrt(x), std::sqrt(x));
    expectClose("cbrt", cp_app_cbrt(x), std::cbrt(x));
    expectClose("log", cp_app_log(x), std::log(x), 1e-11);
    expectClose("log10", cp_app_log10(x), std::log10(x), 1e-11);
    expectClose("log2", cp_app_log2(x), std::log2(x), 1e-11);
  }
  for (double x : {0.25, 0.5, 0.9, 1.0, 1.5, 5.0, 10.0}) {
    expectClose("erf", cp_app_erf(x), std::erf(x), 1e-8);
    expectClose("erfc", cp_app_erfc(x), std::erfc(x), 1e-8);
    expectClose("lgamma", cp_app_lgamma(x), std::lgamma(x), 1e-8);
    expectClose("tgamma", cp_app_tgamma(x), std::tgamma(x), 1e-8);
  }
  for (double x : {-3.0, -1.0, -0.5, 0.0, 0.5, 1.0, 2.0, 3.0}) {
    expectClose("erf", cp_app_erf(x), std::erf(x), 1e-8);
    expectClose("erfc", cp_app_erfc(x), std::erfc(x), 1e-8);
  }
  for (double x : {-0.95, -0.5, 0.0, 0.5, 0.95}) {
    expectClose("asin", cp_app_asin(x), std::asin(x));
    expectClose("acos", cp_app_acos(x), std::acos(x), 1e-9);
    expectClose("atanh", cp_app_atanh(x), std::atanh(x));
  }
  for (double x : {1.0, 1.5, 3.0, 10.0, 100.0}) expectClose("acosh", cp_app_acosh(x), std::acosh(x));

  struct Binary {
    double x;
    double y;
  };
  const Binary pairs[] = {{2.0, 3.0}, {-2.0, 3.0}, {-2.0, -3.0}, {2.0, -3.0},
                          {1.0, 0.0}, {0.0, -1.0}, {3.0, 4.0},   {0.3, 0.4}};
  for (const Binary& pair : pairs) {
    expectClose("pow", cp_app_pow(pair.x, pair.y), std::pow(pair.x, pair.y), 1e-9);
    expectClose("atan2", cp_app_atan2(pair.y, pair.x), std::atan2(pair.y, pair.x));
    expectClose("hypot", cp_app_hypot(pair.x, pair.y), std::hypot(pair.x, pair.y));
    expectClose("fmax", cp_app_fmax(pair.x, pair.y), std::fmax(pair.x, pair.y));
    expectClose("fmin", cp_app_fmin(pair.x, pair.y), std::fmin(pair.x, pair.y));
  }
  for (double x : {-2.5, -1.2, -0.5, 0.0, 0.5, 1.2, 2.5}) {
    expectClose("fabs", cp_app_fabs(x), std::fabs(x));
    expectClose("floor", cp_app_floor(x), std::floor(x));
    expectClose("ceil", cp_app_ceil(x), std::ceil(x));
    expectClose("trunc", cp_app_trunc(x), std::trunc(x));
    expectClose("round", cp_app_round(x), std::round(x));
    EXPECT_EQ(cp_app_llround(x), std::llround(x));
    EXPECT_EQ(cp_app_lround(x), std::lround(x));
  }
  for (double x : {-7.5, -2.0, 0.0, 2.0, 7.5, 123.456}) {
    expectClose("fmod", cp_app_fmod(x, 2.0), std::fmod(x, 2.0));
    int aExp = 0, bExp = 0;
    const double aFrac = cp_app_frexp(x, &aExp);
    const double bFrac = std::frexp(x, &bExp);
    expectClose("frexp", aFrac, bFrac);
    EXPECT_EQ(aExp, bExp);
    expectClose("ldexp", cp_app_ldexp(x, 5), std::ldexp(x, 5));
  }
}

TEST(AppSdkRuntime, AppHelperShimsForwardToHostAndUpdateClock) {
  cp_app_paint_clock_reset();
  gDisplayCalls = 0;
  gLogCalls = 0;
  gFakeMillis = 250;
  gFakeUptimeUs = 1234567;

  cpapp::logInfo("TAG", "hello");
  EXPECT_EQ(gLogCalls, 1);
  EXPECT_EQ(gLastLogLevel, CP_LOG_INFO);
  EXPECT_EQ(gLastLogTag, "TAG");
  EXPECT_EQ(gLastLogMessage, "hello");

  cpapp::logError("ERR", "bad");
  EXPECT_EQ(gLastLogLevel, CP_LOG_ERROR);
  EXPECT_EQ(cpapp::millis(), 250u);
  EXPECT_EQ(cpapp::uptimeUs(), 1234567u);

  cp_app_paint_clock_t snapshot{};
  cp_app_paint_clock_snapshot(&snapshot);
  EXPECT_EQ(snapshot.paint_count, 0u);
  EXPECT_EQ(snapshot.has_painted, 0);

  cpapp::present(CP_REFRESH_FULL);
  EXPECT_EQ(gDisplayCalls, 1);
  EXPECT_EQ(gLastRefreshMode, static_cast<uint32_t>(CP_REFRESH_FULL));
  cpapp::paintClock();
  auto clock = cpapp::paintClock();
  EXPECT_TRUE(clock.hasPainted);
  EXPECT_EQ(clock.paintCount, 1u);
  EXPECT_EQ(clock.firstPaintMillis, 250u);
  EXPECT_EQ(clock.lastPaintMillis, 250u);
  EXPECT_EQ(clock.lastRefreshMode, static_cast<uint32_t>(CP_REFRESH_FULL));

  gFakeMillis = 400;
  cpapp::presentFast();
  EXPECT_EQ(gDisplayCalls, 2);
  clock = cpapp::paintClock();
  EXPECT_EQ(clock.paintCount, 2u);
  EXPECT_EQ(clock.firstPaintMillis, 250u);
  EXPECT_EQ(clock.lastPaintMillis, 400u);
  EXPECT_EQ(clock.lastRefreshMode, static_cast<uint32_t>(CP_REFRESH_FAST));
  EXPECT_EQ(cpapp::millisSinceLastPaint(), 0u);

  gFakeMillis = 475;
  EXPECT_EQ(cpapp::millisSinceLastPaint(), 75u);

  cpapp::resetPaintClock();
  snapshot = {};
  cp_app_paint_clock_snapshot(&snapshot);
  EXPECT_EQ(snapshot.paint_count, 0u);
  EXPECT_EQ(snapshot.has_painted, 0);

  cp_input_snapshot_t source{};
  source.struct_size = sizeof(source);
  source.pressed = CP_BUTTON_CONFIRM;
  source.released = CP_BUTTON_BACK;
  source.held = CP_BUTTON_UP;
  source.touch_x = 120;
  source.touch_y = 240;
  source.touch_flags = CP_TOUCH_TAPPED;
  source.touch_held = 1;
  source.swipe_dir = CP_SWIPE_LEFT;
  source.swipe_start_x = 300;
  source.swipe_start_y = 400;
  const cpapp::InputState converted = cpapp::convertInput(source);
  EXPECT_TRUE(converted.wasPressed(CP_BUTTON_CONFIRM));
  EXPECT_TRUE(converted.wasReleased(CP_BUTTON_BACK));
  EXPECT_TRUE(converted.isHeld(CP_BUTTON_UP));
  EXPECT_EQ(converted.touchX, 120);
  EXPECT_EQ(converted.touchY, 240);
  EXPECT_TRUE(converted.wasTapped());
  EXPECT_TRUE(converted.isTouched());
  EXPECT_EQ(converted.swipeDir, static_cast<uint32_t>(CP_SWIPE_LEFT));
  EXPECT_EQ(converted.swipeStartX, 300);
  EXPECT_EQ(converted.swipeStartY, 400);

  gFakeInput = source;
  gInputPolls = 0;
  const cpapp::InputState polled = cpapp::pollInput();
  EXPECT_EQ(gInputPolls, 1);
  EXPECT_TRUE(polled.wasPressed(CP_BUTTON_CONFIRM));
  EXPECT_EQ(polled.touchY, 240);
  EXPECT_EQ(polled.swipeDir, static_cast<uint32_t>(CP_SWIPE_LEFT));
}
