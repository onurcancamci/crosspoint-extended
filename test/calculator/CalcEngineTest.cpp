#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

#include "CalcEngine.h"
#include "CalcFormat.h"
#include "CalcGraph.h"
#include "CalcStorageFormat.h"
#include "CalcValue.h"

namespace {

constexpr double kPi = 3.14159265358979323846;

struct CalcFixture {
  calc::EvalContext context;
  calc::Ast ast;
  calc::EngineResult result;

  bool eval(const char* text) {
    return calc::evaluateStatement(text, static_cast<int>(std::strlen(text)), context, ast, result);
  }

  double value(const char* text) {
    EXPECT_TRUE(eval(text)) << text << " -> " << calc::errorText(result.error.code);
    return result.value;
  }

  calc::CalcError error(const char* text) {
    eval(text);
    return result.error.code;
  }
};

TEST(CalcValue, FormatsNumbers) {
  char out[32];
  ASSERT_GT(calc::formatNumber(41.28064875252045, out, sizeof(out)), 0);
  EXPECT_STREQ(out, "41.2806487525");

  ASSERT_GT(calc::formatNumber(-0.0, out, sizeof(out)), 0);
  EXPECT_STREQ(out, "0");

  ASSERT_GT(calc::formatNumber(1234567890123.0, out, sizeof(out)), 0);
  EXPECT_STREQ(out, "1.23456789012e+12");

  ASSERT_GT(calc::formatNumber(std::numeric_limits<double>::infinity(), out, sizeof(out)), 0);
  EXPECT_STREQ(out, "\xE2\x88\x9E");

  EXPECT_EQ(calc::formatNumber(1.0, out, 1), 0);
}

TEST(CalcParser, PrecedenceAndImplicitMultiplication) {
  CalcFixture f;
  EXPECT_DOUBLE_EQ(f.value("1 + 2 * 3"), 7.0);
  EXPECT_DOUBLE_EQ(f.value("(1 + 2) * 3"), 9.0);
  EXPECT_DOUBLE_EQ(f.value("-2^2"), -4.0);
  EXPECT_DOUBLE_EQ(f.value("(-2)^2"), 4.0);
  EXPECT_DOUBLE_EQ(f.value("2^3^2"), 512.0);
  EXPECT_DOUBLE_EQ(f.value("2^-3"), 0.125);
  EXPECT_DOUBLE_EQ(f.value("2(3 + 4)"), 14.0);
  EXPECT_DOUBLE_EQ(f.value("2pi"), 2.0 * kPi);
  EXPECT_DOUBLE_EQ(f.value("3sin(30)"), 1.5);
  EXPECT_DOUBLE_EQ(f.value("2 + 3 * 4 - 5 / 5"), 13.0);
}

TEST(CalcParser, UnicodeNormalizationAndGreekVariables) {
  CalcFixture f;
  EXPECT_DOUBLE_EQ(f.value("2\xC3\x97"
                           "3"),
                   6.0);
  EXPECT_DOUBLE_EQ(f.value("8\xC3\xB7"
                           "2"),
                   4.0);
  EXPECT_DOUBLE_EQ(f.value("5\xE2\x88\x92"
                           "2"),
                   3.0);
  EXPECT_DOUBLE_EQ(f.value("\xCF\x80"), kPi);
  EXPECT_TRUE(f.eval("\xCE\xB8 = \xCF\x80/4"));
  EXPECT_NEAR(f.value("\xCE\xB8 * 4"), kPi, 1e-12);
  f.context.angleMode = calc::AngleMode::Radians;
  EXPECT_NEAR(f.value("sin(\xCE\xB8)"), std::sqrt(2.0) / 2.0, 1e-12);
}

TEST(CalcParser, VariablesAssignmentAndAns) {
  CalcFixture f;
  EXPECT_TRUE(f.eval("a = 5"));
  EXPECT_EQ(f.result.kind, calc::StatementKind::Assignment);
  EXPECT_DOUBLE_EQ(f.value("a * 2"), 10.0);

  EXPECT_DOUBLE_EQ(f.value("2 + 3"), 5.0);
  EXPECT_DOUBLE_EQ(f.value("ans * 2"), 10.0);
  EXPECT_DOUBLE_EQ(f.value("ans"), 10.0);

  EXPECT_EQ(f.error("ans = 5"), calc::CalcError::InvalidAssignment);
  EXPECT_EQ(f.error("1 +"), calc::CalcError::Syntax);
  EXPECT_EQ(f.error("missing + 1"), calc::CalcError::UndefinedVariable);
  EXPECT_EQ(f.error("x^2 = 4"), calc::CalcError::RelationNotAllowed);
}

TEST(CalcParser, VariableLimit) {
  CalcFixture f;
  for (int i = 0; i < calc::kMaxVariables; ++i) {
    char expr[16];
    std::snprintf(expr, sizeof(expr), "v%d=1", i);
    ASSERT_TRUE(f.eval(expr)) << i;
  }
  char overflow[16];
  std::snprintf(overflow, sizeof(overflow), "v%d=1", calc::kMaxVariables);
  EXPECT_EQ(f.error(overflow), calc::CalcError::TooManyVariables);
}

TEST(CalcEval, BasicFunctions) {
  CalcFixture f;
  EXPECT_DOUBLE_EQ(f.value("abs(-3)"), 3.0);
  EXPECT_DOUBLE_EQ(f.value("sign(-3)"), -1.0);
  EXPECT_DOUBLE_EQ(f.value("sign(0)"), 0.0);
  EXPECT_DOUBLE_EQ(f.value("min(3, 1, 2)"), 1.0);
  EXPECT_DOUBLE_EQ(f.value("max(3, 1, 2)"), 3.0);
  EXPECT_DOUBLE_EQ(f.value("floor(2.9)"), 2.0);
  EXPECT_DOUBLE_EQ(f.value("ceil(2.1)"), 3.0);
  EXPECT_DOUBLE_EQ(f.value("round(2.5)"), 3.0);
  EXPECT_DOUBLE_EQ(f.value("round(-2.5)"), -3.0);
  EXPECT_DOUBLE_EQ(f.value("sqrt(81)"), 9.0);
  EXPECT_DOUBLE_EQ(f.value("cbrt(27)"), 3.0);
  EXPECT_DOUBLE_EQ(f.value("root(8, 3)"), 2.0);
  EXPECT_DOUBLE_EQ(f.value("exp(1)"), std::exp(1.0));
  EXPECT_DOUBLE_EQ(f.value("ln(e)"), 1.0);
  EXPECT_DOUBLE_EQ(f.value("log(1000)"), 3.0);
  EXPECT_DOUBLE_EQ(f.value("log2(8)"), 3.0);
  EXPECT_DOUBLE_EQ(f.value("logb(2, 8)"), 3.0);
  EXPECT_DOUBLE_EQ(f.value("mod(7, 3)"), 1.0);
  EXPECT_DOUBLE_EQ(f.value("gcd(12, 18)"), 6.0);
  EXPECT_DOUBLE_EQ(f.value("lcm(4, 6)"), 12.0);
  EXPECT_DOUBLE_EQ(f.value("gcd(24, 36, 60)"), 12.0);
  EXPECT_DOUBLE_EQ(f.value("nCr(5, 2)"), 10.0);
  EXPECT_DOUBLE_EQ(f.value("nPr(5, 2)"), 20.0);
  EXPECT_DOUBLE_EQ(f.value("hypot(3, 4)"), 5.0);
  EXPECT_DOUBLE_EQ(f.value("5!"), 120.0);
  EXPECT_DOUBLE_EQ(f.value("50%"), 0.5);
  EXPECT_DOUBLE_EQ(f.value("200 * 10%"), 20.0);
}

TEST(CalcEval, AngleModesAndConversions) {
  CalcFixture f;
  EXPECT_NEAR(f.value("sin(30)"), 0.5, 1e-12);
  EXPECT_NEAR(f.value("cos(60)"), 0.5, 1e-12);
  EXPECT_NEAR(f.value("tan(45)"), 1.0, 1e-12);
  EXPECT_NEAR(f.value("asin(0.5)"), 30.0, 1e-12);
  EXPECT_NEAR(f.value("acos(0.5)"), 60.0, 1e-12);
  EXPECT_NEAR(f.value("atan(1)"), 45.0, 1e-12);
  EXPECT_NEAR(f.value("atan2(1, 1)"), 45.0, 1e-12);
  EXPECT_NEAR(f.value("sec(60)"), 2.0, 1e-12);
  EXPECT_NEAR(f.value("csc(30)"), 2.0, 1e-12);
  EXPECT_NEAR(f.value("cot(45)"), 1.0, 1e-12);
  EXPECT_NEAR(f.value("sinh(1)"), std::sinh(1.0), 1e-12);
  EXPECT_NEAR(f.value("asinh(1)"), std::asinh(1.0), 1e-12);
  EXPECT_NEAR(f.value("toDeg(pi)"), 180.0, 1e-12);
  EXPECT_NEAR(f.value("toRad(180)"), kPi, 1e-12);
  EXPECT_NEAR(f.value("rad(180)"), kPi, 1e-12);
  EXPECT_NEAR(f.value("deg(pi)"), 180.0, 1e-12);
  EXPECT_NEAR(f.value("dms(30.5)"), 30.3, 1e-9);

  f.context.angleMode = calc::AngleMode::Radians;
  EXPECT_NEAR(f.value("sin(pi/2)"), 1.0, 1e-12);
  EXPECT_NEAR(f.value("asin(0.5)"), kPi / 6.0, 1e-12);

  f.context.angleMode = calc::AngleMode::Gradians;
  EXPECT_NEAR(f.value("sin(100)"), 1.0, 1e-12);
  EXPECT_NEAR(f.value("asin(0.5)"), 100.0 / 3.0, 1e-12);
}

TEST(CalcEval, RandomIsDeterministicAndBounded) {
  CalcFixture f;
  f.context.rngState = 12345u;
  const double r1 = f.value("rand()");
  const double r2 = f.value("rand()");
  EXPECT_GE(r1, 0.0);
  EXPECT_LT(r1, 1.0);
  EXPECT_GE(r2, 0.0);
  EXPECT_LT(r2, 1.0);
  EXPECT_NE(r1, r2);

  CalcFixture g;
  g.context.rngState = 12345u;
  EXPECT_DOUBLE_EQ(g.value("rand()"), r1);
  EXPECT_DOUBLE_EQ(g.value("rand()"), r2);

  double ri = f.value("randint(3, 7)");
  EXPECT_GE(ri, 3.0);
  EXPECT_LE(ri, 7.0);
  EXPECT_DOUBLE_EQ(std::floor(ri), ri);
}

TEST(CalcEval, DomainAndErrorHandling) {
  CalcFixture f;
  EXPECT_EQ(f.error("1/0"), calc::CalcError::DivisionByZero);
  // Complex principal branches are returned instead of domain errors.
  ASSERT_TRUE(f.eval("sqrt(-1)"));
  EXPECT_EQ(f.result.resultValue.kind, calc::ValueKind::Complex);
  EXPECT_NEAR(f.result.resultValue.payload.complex.imag, 1.0, 1e-12);
  ASSERT_TRUE(f.eval("log(-1)"));
  EXPECT_EQ(f.result.resultValue.kind, calc::ValueKind::Complex);
  EXPECT_NEAR(f.result.resultValue.payload.complex.imag, kPi / std::log(10.0), 1e-12);
  ASSERT_TRUE(f.eval("asin(2)"));
  EXPECT_EQ(f.result.resultValue.kind, calc::ValueKind::Complex);
  f.eval("(-8)^0.5");
  EXPECT_EQ(f.result.resultValue.kind, calc::ValueKind::Complex);
  EXPECT_EQ(f.error("ln(0)"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("tan(90)"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("0^-1"), calc::CalcError::DivisionByZero);
  EXPECT_EQ(f.error("(-1)!"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("2.5!"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("171!"), calc::CalcError::Overflow);
  EXPECT_EQ(f.error("mod(1, 0)"), calc::CalcError::DivisionByZero);
  EXPECT_EQ(f.error("nCr(3, 5)"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("sin(1, 2)"), calc::CalcError::ArgumentCount);
  EXPECT_EQ(f.error("sin"), calc::CalcError::Syntax);
  EXPECT_EQ(f.error("2e9999"), calc::CalcError::Overflow);
  EXPECT_EQ(f.error("(1 + 2"), calc::CalcError::Syntax);
  EXPECT_EQ(f.error("1 + 2)"), calc::CalcError::Syntax);
  EXPECT_EQ(f.error("cot(0)"), calc::CalcError::Domain);
}

TEST(CalcEval, SolvesSingleVariableEquations) {
  CalcFixture f;
  ASSERT_TRUE(f.eval("solve(x^2 - 4 = 0, x)"));
  EXPECT_EQ(f.result.kind, calc::StatementKind::Solve);
  ASSERT_EQ(f.result.rootCount, 2);
  EXPECT_NEAR(f.result.roots[0], -2.0, 1e-6);
  EXPECT_NEAR(f.result.roots[1], 2.0, 1e-6);
  EXPECT_EQ(f.result.rootVariables[0], static_cast<uint32_t>('x'));

  ASSERT_TRUE(f.eval("solve(2x + 3 = 7, x)"));
  ASSERT_EQ(f.result.rootCount, 1);
  EXPECT_NEAR(f.result.roots[0], 2.0, 1e-6);

  ASSERT_TRUE(f.eval("solve(y^2 - 9, y)"));
  ASSERT_EQ(f.result.rootCount, 2);
  EXPECT_NEAR(f.result.roots[0], -3.0, 1e-6);
  EXPECT_NEAR(f.result.roots[1], 3.0, 1e-6);
  EXPECT_EQ(f.result.rootVariables[0], static_cast<uint32_t>('y'));

  ASSERT_TRUE(f.eval("solve(x^2 + 1 = 0, x)"));
  EXPECT_EQ(f.result.rootCount, 0);

  ASSERT_TRUE(f.eval("solve(sqrt(x) = 2, x, 0, 10)"));
  ASSERT_EQ(f.result.rootCount, 1);
  EXPECT_NEAR(f.result.roots[0], 4.0, 1e-6);

  f.context.angleMode = calc::AngleMode::Radians;
  ASSERT_TRUE(f.eval("solve(sin(x) = 0, x, 0, 2*pi)"));
  ASSERT_GE(f.result.rootCount, 3);
  EXPECT_NEAR(f.result.roots[0], 0.0, 1e-6);
  EXPECT_NEAR(f.result.roots[1], kPi, 1e-6);
  EXPECT_NEAR(f.result.roots[2], 2.0 * kPi, 1e-6);
}

TEST(CalcEval, SolveErrorsAndBounds) {
  CalcFixture f;
  EXPECT_EQ(f.error("solve(x, x, 5, 1)"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("solve(x, 1)"), calc::CalcError::InvalidVariable);
  ASSERT_TRUE(f.eval("solve(x, x, 1)"));
  ASSERT_EQ(f.result.rootCount, 1);
  EXPECT_NEAR(f.result.roots[0], 0.0, 1e-8);
  ASSERT_TRUE(f.eval("solve(x < 1, x)"));
  EXPECT_EQ(f.result.intervalCount, 1);
  EXPECT_TRUE(std::isinf(f.result.intervals[0].lo));
  EXPECT_FALSE(f.result.intervals[0].loClosed);
  EXPECT_DOUBLE_EQ(f.result.intervals[0].hi, 1.0);
  EXPECT_FALSE(f.result.intervals[0].hiClosed);
  EXPECT_EQ(f.error("solve(y^2 - 1 = 0)"), calc::CalcError::UndefinedVariable);
}

TEST(CalcGraph, WindowAndGridMath) {
  calc::GraphWindow w;
  EXPECT_TRUE(calc::windowValid(w));
  calc::panWindow(w, 0.1, 0.0);
  EXPECT_NEAR(w.xmin, -4.8, 1e-12);
  EXPECT_NEAR(w.xmax, 7.2, 1e-12);
  EXPECT_NEAR(calc::niceGridStep(12.0), 2.0, 1e-12);
  EXPECT_NEAR(calc::niceGridStep(8.0), 2.0, 1e-12);
  EXPECT_NEAR(calc::niceGridStep(0.8), 0.2, 1e-12);
  w = calc::GraphWindow{};
  calc::zoomWindow(w, 0.5);
  EXPECT_NEAR(w.xmin, -3.0, 1e-12);
  EXPECT_NEAR(w.xmax, 3.0, 1e-12);
  EXPECT_NEAR(w.ymin, -2.0, 1e-12);
  EXPECT_NEAR(w.ymax, 2.0, 1e-12);
  EXPECT_FALSE(calc::windowValid(calc::GraphWindow{1, 1, -1, 1}));
}

TEST(CalcGraph, SplittingClippingAndEvaluation) {
  const char* text = " sin(x) ; 0.15x^2 - 2 ;; 3 ";
  calc::GraphExprSpan spans[calc::kMaxGraphCurves];
  const int count =
      calc::splitGraphExpressions(text, static_cast<int>(std::strlen(text)), spans, calc::kMaxGraphCurves);
  ASSERT_EQ(count, 3);
  EXPECT_EQ(std::string(text + spans[0].start, spans[0].length), "sin(x)");
  EXPECT_EQ(std::string(text + spans[1].start, spans[1].length), "0.15x^2 - 2");
  EXPECT_EQ(std::string(text + spans[2].start, spans[2].length), "3");

  double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  EXPECT_TRUE(calc::clipSegment(2, 2, 8, 8, 0, 10, 0, 10, x0, y0, x1, y1));
  EXPECT_DOUBLE_EQ(x0, 2);
  EXPECT_DOUBLE_EQ(y1, 8);
  EXPECT_FALSE(calc::clipSegment(-5, -5, -1, -1, 0, 10, 0, 10, x0, y0, x1, y1));
  EXPECT_TRUE(calc::clipSegment(-5, 5, 5, 5, 0, 10, 0, 10, x0, y0, x1, y1));
  EXPECT_NEAR(x0, 0, 1e-9);
  EXPECT_NEAR(x1, 5, 1e-9);

  CalcFixture f;
  calc::ParsedStatement statement;
  const char* expr = "x^2";
  ASSERT_TRUE(calc::parseStatement(expr, 3, f.ast, statement));
  ASSERT_EQ(statement.kind, calc::StatementKind::Expression);
  double y = 0;
  calc::GraphEvalStatus status = calc::GraphEvalStatus::Ok;
  calc::ErrorInfo error;
  EXPECT_TRUE(calc::evaluateGraphExpression(f.ast, statement.root, f.context, static_cast<uint32_t>('x'), 3.0, y,
                                            status, error));
  EXPECT_DOUBLE_EQ(y, 9.0);

  const char* bad = "sqrt(-1)";
  ASSERT_TRUE(calc::parseStatement(bad, static_cast<int>(std::strlen(bad)), f.ast, statement));
  EXPECT_FALSE(calc::evaluateGraphExpression(f.ast, statement.root, f.context, static_cast<uint32_t>('x'), 0.0, y,
                                             status, error));
  EXPECT_EQ(status, calc::GraphEvalStatus::Undefined);
}

TEST(CalcStorageFormat, ConfigRoundTripAndValidation) {
  calc::CalcConfig config;
  config.angleMode = calc::AngleMode::Radians;
  config.xmin = -2.5;
  config.xmax = 7.25;
  config.ymin = -8.0;
  config.ymax = 3.5;
  char text[128];
  ASSERT_GT(calc::formatConfigText(config, text, sizeof(text)), 0);
  calc::CalcConfig parsed;
  ASSERT_TRUE(calc::parseConfigText(text, parsed));
  EXPECT_EQ(parsed.angleMode, calc::AngleMode::Radians);
  EXPECT_DOUBLE_EQ(parsed.xmin, config.xmin);
  EXPECT_DOUBLE_EQ(parsed.xmax, config.xmax);
  EXPECT_DOUBLE_EQ(parsed.ymin, config.ymin);
  EXPECT_DOUBLE_EQ(parsed.ymax, config.ymax);

  config.format.mode = calc::NumberFormatMode::Fraction;
  config.format.significantDigits = 9;
  config.format.decimalPlaces = 2;
  config.format.base = calc::NumberBase::Hex;
  config.format.bitWidth = 64;
  config.format.complexPolar = true;
  config.graphGrid = false;
  ASSERT_GT(calc::formatConfigText(config, text, sizeof(text)), 0);
  ASSERT_TRUE(calc::parseConfigText(text, parsed));
  EXPECT_EQ(parsed.format.mode, calc::NumberFormatMode::Fraction);
  EXPECT_EQ(parsed.format.significantDigits, 9);
  EXPECT_EQ(parsed.format.decimalPlaces, 2);
  EXPECT_EQ(parsed.format.base, calc::NumberBase::Hex);
  EXPECT_EQ(parsed.format.bitWidth, 64);
  EXPECT_TRUE(parsed.format.complexPolar);
  EXPECT_FALSE(parsed.graphGrid);
  // Legacy six-field config remains readable with default format settings.
  ASSERT_TRUE(calc::parseConfigText("1 0 -1 1 -1 1", parsed));
  EXPECT_EQ(parsed.format.mode, calc::NumberFormatMode::Auto);
  // Invalid optional fields are ignored rather than rejecting the config.
  ASSERT_TRUE(calc::parseConfigText("1 0 -1 1 -1 1 99 99 99 99 99 1", parsed));
  EXPECT_EQ(parsed.format.significantDigits, 12);

  EXPECT_FALSE(calc::parseConfigText("", parsed));
  EXPECT_FALSE(calc::parseConfigText("2 0 -1 1 -1 1", parsed));
  EXPECT_FALSE(calc::parseConfigText("1 3 -1 1 -1 1", parsed));
  EXPECT_FALSE(calc::parseConfigText("1 0 1 1 -1 1", parsed));
  EXPECT_FALSE(calc::parseConfigText("1 0 -1 1 5 -1", parsed));
  EXPECT_FALSE(calc::parseConfigText("1 0 nan 1 -1 1", parsed));
}

TEST(CalcStorageFormat, HistoryRoundTripAndCorruption) {
  calc::HistoryEntry entries[3] = {};
  std::strcpy(entries[0].expression, "2+3");
  std::strcpy(entries[0].result, "= 5");
  std::strcpy(entries[1].expression, "\xCE\xB8 = \xCF\x80/4");
  std::strcpy(entries[1].result, "= 0.7853981634");
  const char* text = "CALC1\n2+3\t= 5\n\xCE\xB8 = \xCF\x80/4\t= 0.7853981634\n";
  calc::HistoryEntry out[3] = {};
  const int count = calc::parseHistoryText(text, std::strlen(text), out, 3);
  ASSERT_EQ(count, 2);
  EXPECT_STREQ(out[0].expression, "2+3");
  EXPECT_STREQ(out[0].result, "= 5");
  EXPECT_STREQ(out[1].expression, entries[1].expression);
  EXPECT_STREQ(out[1].result, entries[1].result);

  const char* crlf = "CALC1\r\n1+1\t= 2\r\n";
  EXPECT_EQ(calc::parseHistoryText(crlf, std::strlen(crlf), out, 3), 1);
  EXPECT_EQ(calc::parseHistoryText("CALC2\n1+1\t= 2\n", 17, out, 3), 0);
  EXPECT_EQ(calc::parseHistoryText("CALC1\nmissing-tab\n", 19, out, 3), 0);
  EXPECT_EQ(calc::parseHistoryText("CALC1\n1+1\t", 10, out, 3), 1);
  EXPECT_EQ(calc::parseHistoryText(nullptr, 0, out, 3), 0);
}

TEST(CalcGraph, CurveModesForFunctionAndVerticalLine) {
  CalcFixture f;
  calc::ParsedStatement statement;
  calc::GraphCurveMode mode = calc::GraphCurveMode::YOfX;
  calc::CalcError error = calc::CalcError::None;

  const char* bare = "sin(x)";
  ASSERT_TRUE(calc::parseStatement(bare, static_cast<int>(std::strlen(bare)), f.ast, statement));
  EXPECT_TRUE(calc::graphCurveMode(statement, mode, error));
  EXPECT_EQ(mode, calc::GraphCurveMode::YOfX);

  const char* yEq = "y = sin(x)";
  ASSERT_TRUE(calc::parseStatement(yEq, static_cast<int>(std::strlen(yEq)), f.ast, statement));
  EXPECT_TRUE(calc::graphCurveMode(statement, mode, error));
  EXPECT_EQ(mode, calc::GraphCurveMode::YOfX);
  EXPECT_EQ(statement.kind, calc::StatementKind::Assignment);

  const char* xEq = "x = 3";
  ASSERT_TRUE(calc::parseStatement(xEq, static_cast<int>(std::strlen(xEq)), f.ast, statement));
  EXPECT_TRUE(calc::graphCurveMode(statement, mode, error));
  EXPECT_EQ(mode, calc::GraphCurveMode::XOfY);
  double value = 0.0;
  calc::ErrorInfo evalError;
  ASSERT_TRUE(calc::evaluateNode(f.ast, statement.root, f.context, value, evalError));
  EXPECT_DOUBLE_EQ(value, 3.0);

  const char* other = "a = 3";
  ASSERT_TRUE(calc::parseStatement(other, static_cast<int>(std::strlen(other)), f.ast, statement));
  EXPECT_FALSE(calc::graphCurveMode(statement, mode, error));
  EXPECT_EQ(error, calc::CalcError::InvalidVariable);
}

TEST(CalcEval, SolvesLinearEquationSystems) {
  CalcFixture f;
  ASSERT_TRUE(f.eval("solve(a + 5b = 10; 10a + b = 51)"));
  EXPECT_EQ(f.result.kind, calc::StatementKind::Solve);
  ASSERT_EQ(f.result.rootCount, 2);
  ASSERT_EQ(f.result.rootVariableCount, 2);
  EXPECT_EQ(f.result.rootVariables[0], static_cast<uint32_t>('a'));
  EXPECT_EQ(f.result.rootVariables[1], static_cast<uint32_t>('b'));
  EXPECT_NEAR(f.result.roots[0], 5.0, 1e-9);
  EXPECT_NEAR(f.result.roots[1], 1.0, 1e-9);

  ASSERT_TRUE(f.eval("solve(y + 2x = 7; y - x = 1)"));
  ASSERT_EQ(f.result.rootCount, 2);
  EXPECT_EQ(f.result.rootVariables[0], static_cast<uint32_t>('x'));
  EXPECT_EQ(f.result.rootVariables[1], static_cast<uint32_t>('y'));
  EXPECT_NEAR(f.result.roots[0], 2.0, 1e-9);
  EXPECT_NEAR(f.result.roots[1], 3.0, 1e-9);

  ASSERT_TRUE(f.eval("solve(x + y + z = 6; x - y = 0; z = 2)"));
  ASSERT_EQ(f.result.rootCount, 3);
  EXPECT_EQ(f.result.rootVariables[0], static_cast<uint32_t>('x'));
  EXPECT_EQ(f.result.rootVariables[1], static_cast<uint32_t>('y'));
  EXPECT_EQ(f.result.rootVariables[2], static_cast<uint32_t>('z'));
  EXPECT_NEAR(f.result.roots[0], 2.0, 1e-9);
  EXPECT_NEAR(f.result.roots[1], 2.0, 1e-9);
  EXPECT_NEAR(f.result.roots[2], 2.0, 1e-9);

  ASSERT_TRUE(f.eval("solve(0.5x + y = 2; x - y = 1)"));
  ASSERT_EQ(f.result.rootCount, 2);
  EXPECT_NEAR(f.result.roots[0], 2.0, 1e-9);
  EXPECT_NEAR(f.result.roots[1], 1.0, 1e-9);
}

TEST(CalcEval, LinearSystemErrors) {
  CalcFixture f;
  ASSERT_TRUE(f.eval("solve(x*y = 6; x + y = 5)"));
  ASSERT_EQ(f.result.rootCount, 2);
  EXPECT_NEAR(f.result.roots[0] * f.result.roots[1], 6.0, 1e-6);
  EXPECT_NEAR(f.result.roots[0] + f.result.roots[1], 5.0, 1e-6);
  EXPECT_EQ(f.error("solve(x + y = 2; 2x + 2y = 4)"), calc::CalcError::SingularSystem);
  EXPECT_EQ(f.error("solve(x + y = 1; z = 2)"), calc::CalcError::InvalidSystem);
  EXPECT_EQ(f.error("solve(x = 1; y + 1)"), calc::CalcError::InvalidVariable);
  EXPECT_EQ(f.error("solve(a + 5b = 10; 10a + b = 51;)"), calc::CalcError::Syntax);
}

std::string formatResult(CalcFixture& f, const char* expr, calc::NumberFormatSettings settings = {}) {
  EXPECT_TRUE(f.eval(expr)) << expr << " -> " << calc::errorText(f.result.error.code);
  char buffer[256];
  if (calc::formatValue(f.result.resultValue, &f.context.workspace, buffer, sizeof(buffer), settings) <= 0) {
    return "";
  }
  return buffer;
}

TEST(CalcExactComplex, ExactRationalsAndFormats) {
  CalcFixture f;
  ASSERT_TRUE(f.eval("1/3 + 1/6"));
  ASSERT_EQ(f.result.resultValue.kind, calc::ValueKind::Rational);
  EXPECT_EQ(f.result.resultValue.payload.rational.numerator, 1);
  EXPECT_EQ(f.result.resultValue.payload.rational.denominator, 2);
  ASSERT_TRUE(f.eval("0.1 + 0.2"));
  ASSERT_EQ(f.result.resultValue.kind, calc::ValueKind::Rational);
  EXPECT_EQ(f.result.resultValue.payload.rational.numerator, 3);
  EXPECT_EQ(f.result.resultValue.payload.rational.denominator, 10);
  ASSERT_TRUE(f.eval("(1/3)*3"));
  EXPECT_DOUBLE_EQ(f.result.value, 1.0);
  calc::NumberFormatSettings fraction;
  fraction.mode = calc::NumberFormatMode::Fraction;
  EXPECT_EQ(formatResult(f, "1/3", fraction), "1/3");
  calc::NumberFormatSettings fixed;
  fixed.mode = calc::NumberFormatMode::Fixed;
  fixed.decimalPlaces = 2;
  EXPECT_EQ(formatResult(f, "1/3", fixed), "0.33");
  calc::NumberFormatSettings sci;
  sci.mode = calc::NumberFormatMode::Scientific;
  sci.significantDigits = 3;
  EXPECT_EQ(formatResult(f, "1234", sci), "1.23e+03");
  calc::NumberFormatSettings eng;
  eng.mode = calc::NumberFormatMode::Engineering;
  eng.significantDigits = 4;
  EXPECT_EQ(formatResult(f, "12345", eng), "12.35e+03");
}

TEST(CalcExactComplex, ComplexArithmeticAndFunctions) {
  CalcFixture f;
  EXPECT_DOUBLE_EQ(f.value("i^2"), -1.0);
  ASSERT_TRUE(f.eval("(2+3i)*(4-i)"));
  ASSERT_EQ(f.result.resultValue.kind, calc::ValueKind::Complex);
  EXPECT_DOUBLE_EQ(f.result.resultValue.payload.complex.real, 11.0);
  EXPECT_DOUBLE_EQ(f.result.resultValue.payload.complex.imag, 10.0);
  ASSERT_TRUE(f.eval("conj(3+4i)"));
  EXPECT_DOUBLE_EQ(f.result.resultValue.payload.complex.real, 3.0);
  EXPECT_DOUBLE_EQ(f.result.resultValue.payload.complex.imag, -4.0);
  EXPECT_DOUBLE_EQ(f.value("abs(3+4i)"), 5.0);
  EXPECT_DOUBLE_EQ(f.value("re(3+4i)"), 3.0);
  EXPECT_DOUBLE_EQ(f.value("im(3+4i)"), 4.0);
  EXPECT_NEAR(f.value("arg(1+i)"), kPi / 4.0, 1e-12);
  EXPECT_NEAR(f.value("polar(3+4i)[2]"), std::atan2(4.0, 3.0), 1e-12);
  ASSERT_TRUE(f.eval("(1+i)^2"));
  EXPECT_NEAR(f.result.resultValue.payload.complex.real, 0.0, 1e-12);
  EXPECT_NEAR(f.result.resultValue.payload.complex.imag, 2.0, 1e-12);
  ASSERT_TRUE(f.eval("ln(-1)"));
  EXPECT_NEAR(f.result.resultValue.payload.complex.imag, kPi, 1e-12);
  ASSERT_TRUE(f.eval("exp(i*pi)"));
  EXPECT_NEAR(f.result.resultValue.payload.complex.real, -1.0, 1e-12);
  EXPECT_NEAR(f.result.resultValue.payload.complex.imag, 0.0, 1e-12);
  calc::NumberFormatSettings polar;
  polar.complexPolar = true;
  ASSERT_TRUE(f.eval("3+4i"));
  char out[64];
  ASSERT_GT(calc::formatValue(f.result.resultValue, &f.context.workspace, out, sizeof(out), polar), 0);
  EXPECT_NE(std::strstr(out, "5"), nullptr);
}

TEST(CalcCalculus, NumericCalculus) {
  CalcFixture f;
  f.context.angleMode = calc::AngleMode::Radians;
  EXPECT_NEAR(f.value("deriv(sin(x), x, 0)"), 1.0, 1e-7);
  EXPECT_NEAR(f.value("nderiv(x^3, x, 2)"), 12.0, 1e-5);
  EXPECT_NEAR(f.value("integral(x^2, x, 0, 3)"), 9.0, 1e-7);
  f.context.angleMode = calc::AngleMode::Radians;
  EXPECT_NEAR(f.value("integral(sin(x), x, 0, pi)"), 2.0, 1e-7);
  EXPECT_NEAR(f.value("sum(k^2, k, 1, 10)"), 385.0, 1e-9);
  EXPECT_NEAR(f.value("prod(k, k, 1, 5)"), 120.0, 1e-9);
  EXPECT_NEAR(f.value("limit(sin(x)/x, x, 0)"), 1.0, 1e-4);
  EXPECT_EQ(f.error("limit(1/x, x, 0)"), calc::CalcError::LimitDoesNotExist);
  EXPECT_EQ(f.error("integral(1/x, x, 0, 1)"), calc::CalcError::DivisionByZero);
  EXPECT_NEAR(f.value("limit((x^2 - 1)/(x - 1), x, 1)"), 2.0, 1e-9);
  EXPECT_NEAR(f.value("limit((1 - cos(x))/x^2, x, 0)"), 0.5, 1e-9);
}

TEST(CalcSolver, ExpandedSolver) {
  CalcFixture f;
  ASSERT_TRUE(f.eval("solve(x^3 - 6x^2 + 11x - 6 = 0, x)"));
  ASSERT_GE(f.result.rootCount, 3);
  EXPECT_NEAR(f.result.roots[0], 1.0, 1e-5);
  EXPECT_NEAR(f.result.roots[1], 2.0, 1e-5);
  EXPECT_NEAR(f.result.roots[2], 3.0, 1e-5);
  ASSERT_TRUE(f.eval("solve(x^2 + 1 = 0, x)"));
  EXPECT_EQ(f.result.rootCount, 0);
  ASSERT_EQ(f.result.complexRootCount, 2);
  EXPECT_NEAR(std::fabs(f.result.complexRoots[0].imag), 1.0, 1e-6);
  ASSERT_TRUE(f.eval("solve((x - 1)^2 = 0, x)"));
  ASSERT_GE(f.result.rootCount, 1);
  EXPECT_NEAR(f.result.roots[0], 1.0, 1e-4);
  ASSERT_TRUE(f.eval("solve(x^3 - 8 = 0, x, 2.1)"));
  ASSERT_GE(f.result.rootCount, 1);
  EXPECT_NEAR(f.result.roots[0], 2.0, 1e-6);
  ASSERT_TRUE(f.eval("solve(x^2 - 4 < 0, x)"));
  ASSERT_EQ(f.result.intervalCount, 1);
  EXPECT_NEAR(f.result.intervals[0].lo, -2.0, 1e-6);
  EXPECT_NEAR(f.result.intervals[0].hi, 2.0, 1e-6);
  ASSERT_TRUE(f.eval("solve(x^2 - 4 >= 0, x)"));
  ASSERT_EQ(f.result.intervalCount, 2);
}

TEST(CalcVariables, NamedVariablesUserFunctionsAndStorage) {
  CalcFixture f;
  ASSERT_TRUE(f.eval("rate = 5")) << calc::errorText(f.result.error.code);
  EXPECT_DOUBLE_EQ(f.value("rate * 2"), 10.0);
  ASSERT_TRUE(f.eval("f(x) = x^2 + 1"));
  EXPECT_EQ(f.result.kind, calc::StatementKind::FunctionDefinition);
  EXPECT_DOUBLE_EQ(f.value("f(3)"), 10.0);
  ASSERT_TRUE(f.eval("g(x,y) = x*y + 2"));
  EXPECT_DOUBLE_EQ(f.value("g(3, 4)"), 14.0);
  ASSERT_TRUE(f.eval("x = 7"));
  ASSERT_TRUE(f.eval("h(x) = x + 1"));
  EXPECT_DOUBLE_EQ(f.value("h(2)"), 3.0);
  EXPECT_DOUBLE_EQ(f.value("x"), 7.0);
  ASSERT_TRUE(f.eval("inner(y) = y * 2"));
  ASSERT_TRUE(f.eval("outer(x) = inner(x) + 1"));
  EXPECT_DOUBLE_EQ(f.value("outer(5)"), 11.0);
  ASSERT_TRUE(f.eval("r0(x) = r1(x) + 1"));
  ASSERT_TRUE(f.eval("r1(x) = r2(x) + 1"));
  ASSERT_TRUE(f.eval("r2(x) = r3(x) + 1"));
  ASSERT_TRUE(f.eval("r3(x) = r4(x) + 1"));
  ASSERT_TRUE(f.eval("r4(x) = x"));
  // Depth is capped at kMaxUserCallDepth (4 active frames).
  EXPECT_EQ(f.error("r0(0)"), calc::CalcError::TooComplex);

  const char* text = "CALC1\nV rate=5\nF f(x)=x^2+1\n";
  calc::SavedDefinitionsView view;
  ASSERT_TRUE(calc::parseVarsText(text, std::strlen(text), view));
  ASSERT_EQ(view.count, 2);
  CalcFixture loaded;
  for (int i = 0; i < view.count; ++i) {
    ASSERT_TRUE(loaded.eval(std::string(text + view.start[i], view.length[i]).c_str()));
  }
  EXPECT_DOUBLE_EQ(loaded.value("rate + 1"), 6.0);
  EXPECT_DOUBLE_EQ(loaded.value("f(4)"), 17.0);
  EXPECT_FALSE(calc::parseVarsText("CALC2\nV a=1\n", 12, view));
  EXPECT_TRUE(calc::parseVarsText("CALC1\nV bad\nF f(x)=x\n", 23, view));
  EXPECT_EQ(view.count, 1);
  const char* tagged = "CALC1\nV s#s=x^2 + 1\nV L#l={1,2}\n";
  ASSERT_TRUE(calc::parseVarsText(tagged, std::strlen(tagged), view));
  EXPECT_EQ(view.count, 2);
}

TEST(CalcCollections, StatsFinanceAndNumberTheory) {
  CalcFixture f;
  EXPECT_DOUBLE_EQ(f.value("mean({1,2,3,4})"), 2.5);
  EXPECT_DOUBLE_EQ(f.value("median({3,1,2})"), 2.0);
  EXPECT_DOUBLE_EQ(f.value("mode({1,2,2,3})"), 2.0);
  EXPECT_NEAR(f.value("stdev({1,2,3,4})"), std::sqrt(5.0 / 3.0), 1e-12);
  EXPECT_NEAR(f.value("stdevp({1,2,3,4})"), std::sqrt(1.25), 1e-12);
  EXPECT_DOUBLE_EQ(f.value("{10,20,30}[2]"), 20.0);
  EXPECT_EQ(f.error("{1,2,3}[4]"), calc::CalcError::Domain);
  EXPECT_EQ(formatResult(f, "{10,20,30,40}[2:3]", {}), "{20, 30}");
  EXPECT_EQ(formatResult(f, "{1,2}+{3,4}", {}), "{1, 2, 3, 4}");
  ASSERT_TRUE(f.eval("L1 = {1,2}"));
  ASSERT_TRUE(f.eval("L2 = {3,4}"));
  for (int i = 0; i < 6; ++i) {
    EXPECT_DOUBLE_EQ(f.value("sum(L1+L2)"), 10.0) << i;
    EXPECT_DOUBLE_EQ(f.value("prod(L1+L2)"), 24.0) << i;
  }
  f.context.clearVariables();
  EXPECT_DOUBLE_EQ(f.value("sum({1,2,3,4})"), 10.0);
  EXPECT_DOUBLE_EQ(f.value("prod({1,2,3,4})"), 24.0);
  EXPECT_EQ(formatResult(f, "sort({3,1,2})", {}), "{1, 2, 3}");
  EXPECT_EQ(formatResult(f, "linreg({1,2,3},{2,4,6})", {}), "{2, 0}");
  EXPECT_EQ(formatResult(f, "quadreg({1,2,3},{1,4,9})", {}), "{1, 0, 0}");
  EXPECT_NEAR(f.value("corr({1,2,3},{2,4,6})"), 1.0, 1e-12);
  EXPECT_NEAR(f.value("covar({1,2,3},{2,4,6})"), 2.0, 1e-12);
  EXPECT_NEAR(f.value("normalcdf(0)"), 0.5, 1e-12);
  EXPECT_NEAR(f.value("normalcdf(0,1,0,1)"), 0.3413447460685429, 1e-9);
  EXPECT_NEAR(f.value("normalpdf(0)"), 0.3989422804014327, 1e-12);
  EXPECT_NEAR(f.value("invnorm(0.975,0,1)"), 1.959963984540054, 1e-6);
  EXPECT_NEAR(f.value("binompdf(2,4,0.5)"), 0.375, 1e-12);
  EXPECT_NEAR(f.value("binomcdf(2,4,0.5)"), 0.6875, 1e-12);
  EXPECT_NEAR(f.value("pv(0.05,10,-100)"), 772.1734929184818, 1e-6);
  EXPECT_NEAR(f.value("fv(0.05,10,-100)"), 1257.789253554883, 1e-6);
  EXPECT_NEAR(f.value("pmt(0.05,10,1000)"), -129.5045749654566, 1e-6);
  EXPECT_NEAR(f.value("nper(0.05,-100,772.1734929)"), 10.0, 1e-4);
  EXPECT_NEAR(f.value("rate(10,-100,772.1734929)"), 0.05, 1e-4);
  EXPECT_NEAR(f.value("npv(0.1,{100,100})"), 173.55371900826446, 1e-6);
  EXPECT_NEAR(f.value("irr({-100,110})"), 0.1, 1e-6);
  EXPECT_NEAR(f.value("poissonpdf(2, 3)"), std::exp(-3.0) * 9.0 / 2.0, 1e-12);
  EXPECT_NEAR(f.value("poissoncdf(1, 3)"), std::exp(-3.0) * 4.0, 1e-12);
  EXPECT_NEAR(f.value("geompdf(3, 0.5)"), 0.125, 1e-12);
  EXPECT_NEAR(f.value("geomcdf(3, 0.5)"), 0.875, 1e-12);
  EXPECT_EQ(formatResult(f, "amort(0.05, 10, 1000)"), "{129.504574965, 295.045749655, 1295.04574965}");
  EXPECT_EQ(formatResult(f, "amortrow(0.05, 10, 1000, 1)"), "{129.504574965, 50, 79.5045749655, 920.495425035}");
  ASSERT_TRUE(f.eval("isprime(97)"));
  EXPECT_EQ(f.result.resultValue.kind, calc::ValueKind::Bool);
  EXPECT_TRUE(f.result.resultValue.payload.boolean);
  EXPECT_EQ(formatResult(f, "primefactors(12)", {}), "{2, 2, 3}");
  EXPECT_EQ(formatResult(f, "divisors(12)", {}), "{1, 2, 3, 4, 6, 12}");
  EXPECT_DOUBLE_EQ(f.value("totient(9)"), 6.0);
  EXPECT_DOUBLE_EQ(f.value("modinv(3, 11)"), 4.0);
  EXPECT_DOUBLE_EQ(f.value("modpow(2, 10, 1000)"), 24.0);
  EXPECT_DOUBLE_EQ(f.value("fib(10)"), 55.0);
  EXPECT_DOUBLE_EQ(f.value("gamma(5)"), 24.0);
  EXPECT_NEAR(f.value("erf(0)"), 0.0, 1e-12);
}

TEST(CalcMatrixOperations, MatricesAndLinearAlgebra) {
  CalcFixture f;
  ASSERT_TRUE(f.eval("[1,2;3,4]"));
  ASSERT_EQ(f.result.resultValue.kind, calc::ValueKind::Matrix);
  EXPECT_DOUBLE_EQ(f.value("det([1,2;3,4])"), -2.0);
  EXPECT_DOUBLE_EQ(f.value("trace([1,2;3,4])"), 5.0);
  EXPECT_EQ(formatResult(f, "transpose([1,2;3,4])", {}), "[1, 3; 2, 4]");
  EXPECT_EQ(formatResult(f, "inv([1,2;3,4])", {}), "[-2, 1; 1.5, -0.5]");
  EXPECT_EQ(formatResult(f, "identity(3)", {}), "[1, 0, 0; 0, 1, 0; 0, 0, 1]");
  EXPECT_EQ(formatResult(f, "[1,2;3,4]*[5;6]", {}), "[17; 39]");
  EXPECT_EQ(formatResult(f, "[1,1;0,1]^3", {}), "[1, 3; 0, 1]");
  EXPECT_DOUBLE_EQ(f.value("rank([1,2;2,4])"), 1.0);
  EXPECT_DOUBLE_EQ(f.value("dot([1,2,3],[4,5,6])"), 32.0);
  EXPECT_EQ(formatResult(f, "cross([1,0,0],[0,1,0])", {}), "{0, 0, 1}");
  EXPECT_DOUBLE_EQ(f.value("norm({3,4})"), 5.0);
  EXPECT_EQ(f.error("det([1,2,3;4,5,6])"), calc::CalcError::DimensionMismatch);
  EXPECT_EQ(f.error("inv([1,2;2,4])"), calc::CalcError::NotInvertible);
  ASSERT_TRUE(f.eval("A = [1,2;3,4]"));
  ASSERT_TRUE(f.eval("B = [5;6]"));
  ASSERT_TRUE(f.eval("solve(A*X = B, X)"));
  ASSERT_EQ(f.result.resultValue.kind, calc::ValueKind::Matrix);
  const calc::ValueMatrix* solution = f.context.workspace.matrixAt(f.result.resultValue.payload.handle);
  ASSERT_NE(solution, nullptr);
  EXPECT_NEAR(solution->values()[0].payload.real, -4.0, 1e-9);
  EXPECT_NEAR(solution->values()[1].payload.real, 4.5, 1e-9);
}

TEST(CalcUnitsAndBases, UnitsConstantsAndProgrammer) {
  CalcFixture f;
  calc::NumberFormatSettings settings;
  const std::string feet = formatResult(f, "5 m to ft", settings);
  EXPECT_NE(feet.find("16.404"), std::string::npos) << feet;
  EXPECT_NE(feet.find("ft"), std::string::npos) << feet;
  const std::string speed = formatResult(f, "100 km/h to m/s", settings);
  EXPECT_NE(speed.find("27.777"), std::string::npos) << speed;
  const std::string temp = formatResult(f, "25 degC to degF", settings);
  EXPECT_NE(temp.find("77"), std::string::npos) << temp;
  const std::string sum = formatResult(f, "1 m + 1 ft", settings);
  EXPECT_NE(sum.find("1.304"), std::string::npos) << sum;
  EXPECT_EQ(f.error("1 m + 1 s"), calc::CalcError::UnitMismatch);
  EXPECT_EQ(f.error("5 m to s"), calc::CalcError::UnitMismatch);
  EXPECT_NE(formatResult(f, "c", settings).find("299792458"), std::string::npos);
  ASSERT_TRUE(f.eval("5 km to m"));
  ASSERT_EQ(f.result.resultValue.kind, calc::ValueKind::Unit);
  const calc::UnitQuantity* kmAsMeters = f.context.workspace.unitAt(f.result.resultValue.payload.handle);
  ASSERT_NE(kmAsMeters, nullptr);
  EXPECT_NEAR(kmAsMeters->siValue, 5000.0, 1e-9);
  EXPECT_DOUBLE_EQ(f.value("0xFF"), 255.0);
  EXPECT_DOUBLE_EQ(f.value("0b1010 and 0b0110"), 2.0);
  EXPECT_DOUBLE_EQ(f.value("0o17"), 15.0);
  EXPECT_DOUBLE_EQ(f.value("1 << 4"), 16.0);
  EXPECT_DOUBLE_EQ(f.value("32 >> 2"), 8.0);
  EXPECT_DOUBLE_EQ(f.value("not 0"), -1.0);
  EXPECT_DOUBLE_EQ(f.value("shl(3, 2)"), 12.0);
  char buffer[32];
  ASSERT_GT(calc::formatIntegerBase(255, calc::NumberBase::Hex, 32, buffer, sizeof(buffer)), 0);
  EXPECT_STREQ(buffer, "0xFF");
  ASSERT_GT(calc::formatIntegerBase(10, calc::NumberBase::Bin, 32, buffer, sizeof(buffer)), 0);
  EXPECT_STREQ(buffer, "0b1010");
  ASSERT_GT(calc::formatIntegerBase(15, calc::NumberBase::Oct, 32, buffer, sizeof(buffer)), 0);
  EXPECT_STREQ(buffer, "0o17");
  calc::NumberFormatSettings hex;
  hex.base = calc::NumberBase::Hex;
  EXPECT_EQ(formatResult(f, "255", hex), "0xFF");
  EXPECT_EQ(formatResult(f, "hex(255)"), "0xFF");
  EXPECT_EQ(formatResult(f, "bin(10)"), "0b1010");
  EXPECT_EQ(formatResult(f, "oct(15)"), "0o17");
  EXPECT_EQ(formatResult(f, "dec(255)"), "255");
  ASSERT_TRUE(f.eval("hex(255)"));
  EXPECT_EQ(f.result.resultValue.kind, calc::ValueKind::Text);
}

TEST(CalcGraphExpansion, ClassificationAndAnalysis) {
  calc::GraphPlotInfo info;
  calc::CalcError error = calc::CalcError::None;
  const char* param = "(sin(t), cos(t))";
  ASSERT_TRUE(calc::classifyGraphExpression(param, std::strlen(param), info, error));
  EXPECT_EQ(info.kind, calc::GraphPlotKind::Parametric);
  EXPECT_EQ(info.expressionCount, 2);
  const char* polar = "r = 1 + cos(theta)";
  ASSERT_TRUE(calc::classifyGraphExpression(polar, std::strlen(polar), info, error));
  EXPECT_EQ(info.kind, calc::GraphPlotKind::Polar);
  const char* implicit = "x^2 + y^2 = 25";
  ASSERT_TRUE(calc::classifyGraphExpression(implicit, std::strlen(implicit), info, error));
  EXPECT_EQ(info.kind, calc::GraphPlotKind::Implicit);
  const char* inequality = "x^2 - 4 < 0";
  ASSERT_TRUE(calc::classifyGraphExpression(inequality, std::strlen(inequality), info, error));
  EXPECT_EQ(info.kind, calc::GraphPlotKind::Inequality);
  const char* yForm = "y = sin(x)";
  ASSERT_TRUE(calc::classifyGraphExpression(yForm, std::strlen(yForm), info, error));
  EXPECT_EQ(info.kind, calc::GraphPlotKind::FunctionY);
  const char* xForm = "x = 3";
  ASSERT_TRUE(calc::classifyGraphExpression(xForm, std::strlen(xForm), info, error));
  EXPECT_EQ(info.kind, calc::GraphPlotKind::FunctionX);
  const char* seqForm = "seq(n^2, n, 1, 10)";
  ASSERT_TRUE(calc::classifyGraphExpression(seqForm, std::strlen(seqForm), info, error));
  EXPECT_EQ(info.kind, calc::GraphPlotKind::Sequence);
  ASSERT_EQ(info.expressionCount, 4);
  EXPECT_EQ(std::string(seqForm + info.exprStart[0], info.exprLength[0]), "n^2");
  EXPECT_EQ(std::string(seqForm + info.exprStart[1], info.exprLength[1]), "n");
  EXPECT_EQ(std::string(seqForm + info.exprStart[2], info.exprLength[2]), "1");
  EXPECT_EQ(std::string(seqForm + info.exprStart[3], info.exprLength[3]), "10");
  CalcFixture sf;
  calc::ParsedStatement seqStatement;
  ASSERT_TRUE(calc::parseStatement(seqForm + info.exprStart[0], info.exprLength[0], sf.ast, seqStatement));
  double seqValue = 0.0;
  calc::GraphEvalStatus seqStatus = calc::GraphEvalStatus::Ok;
  calc::ErrorInfo seqError;
  ASSERT_TRUE(calc::evaluateGraphExpressionNamed(sf.ast, seqStatement.root, sf.context, "n", 1, 4.0, seqValue,
                                                 seqStatus, seqError));
  EXPECT_DOUBLE_EQ(seqValue, 16.0);
  const char* pairText = "x = 10y; y = x^2 + 5";
  calc::GraphExprSpan pairSpans[3];
  ASSERT_EQ(calc::splitGraphExpressions(pairText, std::strlen(pairText), pairSpans, 3), 2);
  for (int i = 0; i < 2; ++i) {
    const char* segment = pairText + pairSpans[i].start;
    ASSERT_TRUE(calc::classifyGraphExpression(segment, pairSpans[i].length, info, error)) << i;
    CalcFixture pairFixture;
    calc::ParsedStatement pairStatement;
    ASSERT_TRUE(calc::parseStatement(segment + info.exprStart[0], info.exprLength[0], pairFixture.ast, pairStatement))
        << i;
    EXPECT_EQ(pairStatement.kind, calc::StatementKind::Expression);
  }
  calc::GraphWindow scaled;
  calc::zoomWindowX(scaled, 0.5);
  EXPECT_DOUBLE_EQ(scaled.xmin, -3.0);
  EXPECT_DOUBLE_EQ(scaled.ymin, -4.0);
  scaled = calc::GraphWindow{};
  calc::zoomWindowY(scaled, 0.5);
  EXPECT_DOUBLE_EQ(scaled.ymin, -2.0);
  EXPECT_DOUBLE_EQ(scaled.xmin, -6.0);

  CalcFixture f;
  const char* expr = "x^2 - 4";
  calc::ParsedStatement statement;
  ASSERT_TRUE(calc::parseStatement(expr, std::strlen(expr), f.ast, statement));
  calc::GraphAnalysisResult analysis;
  const calc::GraphWindow window{-6.0, 6.0, -10.0, 10.0};
  ASSERT_TRUE(calc::analyzeFunctionGraph(f.ast, statement.root, f.context, window, analysis, f.result.error));
  ASSERT_GE(analysis.rootCount, 2);
  bool foundNegative = false;
  bool foundPositive = false;
  for (int i = 0; i < analysis.rootCount; ++i) {
    if (std::fabs(analysis.roots[i] + 2.0) < 1e-3) foundNegative = true;
    if (std::fabs(analysis.roots[i] - 2.0) < 1e-3) foundPositive = true;
  }
  EXPECT_TRUE(foundNegative);
  EXPECT_TRUE(foundPositive);
  EXPECT_TRUE(analysis.hasIntegral);
  EXPECT_NEAR(analysis.integral, 96.0, 1e-3);
  EXPECT_GE(analysis.extremumCount, 1);
  calc::GraphSampleRow sample;
  ASSERT_TRUE(calc::sampleGraphFunction(f.ast, statement.root, f.context, window, 0, 11, sample, f.result.error));
  EXPECT_DOUBLE_EQ(sample.x, -6.0);
  EXPECT_DOUBLE_EQ(sample.y, 32.0);

  const uint8_t rootA = statement.root;
  calc::Ast secondAst;
  const char* lineExpr = "x";
  ASSERT_TRUE(calc::parseStatement(lineExpr, std::strlen(lineExpr), secondAst, statement));
  calc::GraphIntersectionResult intersections;
  const calc::GraphWindow unitWindow{-4.0, 4.0, -8.0, 8.0};
  ASSERT_TRUE(calc::findFunctionIntersections(f.ast, rootA, secondAst, statement.root, f.context, unitWindow,
                                              intersections, f.result.error));
  ASSERT_EQ(intersections.count, 2);
  for (int i = 0; i < intersections.count; ++i) {
    const double x = intersections.x[i];
    EXPECT_NEAR(x * x - 4.0, x, 1e-4);
    EXPECT_NEAR(intersections.y[i], x, 1e-4);
  }
}

TEST(CalcLimits, MatchesTi84Capacities) {
  CalcFixture f;

  // AST node capacity above the old 96-node cap, still bounded below the uint8_t sentinel.
  std::string sum80;
  for (int i = 0; i < 80; ++i) {
    if (i > 0) sum80 += '+';
    sum80 += '1';
  }
  EXPECT_DOUBLE_EQ(f.value(sum80.c_str()), 80.0);
  std::string sum130;
  for (int i = 0; i < 130; ++i) {
    if (i > 0) sum130 += '+';
    sum130 += '1';
  }
  EXPECT_EQ(f.error(sum130.c_str()), calc::CalcError::TooComplex);

  // Graph supports 10 curves like the TI-84 Y= editor.
  std::string curves;
  for (int i = 0; i < calc::kMaxGraphCurves; ++i) {
    if (i > 0) curves += ';';
    curves += 'x';
  }
  calc::GraphExprSpan spans[calc::kMaxGraphCurves];
  EXPECT_EQ(calc::splitGraphExpressions(curves.c_str(), static_cast<int>(curves.size()), spans, calc::kMaxGraphCurves),
            calc::kMaxGraphCurves);

  // Polynomial root finder handles degree above the old 16-degree cap.
  ASSERT_TRUE(f.eval("solve(x^17 - 1 = 0, x)")) << calc::errorText(f.result.error.code);
  EXPECT_EQ(f.result.rootCount + f.result.complexRootCount, 17);

  // Linear systems handle 10 unknowns.
  std::string system = "solve(";
  for (int i = 1; i <= calc::kMaxLinearUnknowns; ++i) {
    if (i > 1) system += ';';
    system += "x" + std::to_string(i) + "=" + std::to_string(i);
  }
  system += ")";
  ASSERT_TRUE(f.eval(system.c_str())) << calc::errorText(f.result.error.code);
  ASSERT_EQ(f.result.rootCount, calc::kMaxLinearUnknowns);
  for (int i = 0; i < f.result.rootCount; ++i) {
    const std::string name = f.result.rootVariableNames[i];
    ASSERT_GE(name.size(), 2u) << name;
    const int index = std::stoi(name.substr(1));
    EXPECT_NEAR(f.result.roots[i], static_cast<double>(index), 1e-9);
  }

  // Lists reach 999 elements, including statistics and long-vector kernels.
  calc::Value data = f.context.workspace.makeListValue(calc::kMaxListLength);
  ASSERT_EQ(data.kind, calc::ValueKind::List);
  calc::ValueList* list = f.context.workspace.listAt(data.payload.handle);
  ASSERT_NE(list, nullptr);
  for (int i = 0; i < calc::kMaxListLength; ++i) list->values()[i] = calc::Value::real(i + 1);
  ASSERT_TRUE(f.context.setVariableValue("data", 4, 0, data));
  EXPECT_DOUBLE_EQ(f.value("mean(data)"), 500.0);
  EXPECT_DOUBLE_EQ(f.value("median(data)"), 500.0);
  EXPECT_EQ(f.error("median({})"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("mode({})"), calc::CalcError::Domain);
  EXPECT_EQ(formatResult(f, "sort({})"), "{}");
  EXPECT_DOUBLE_EQ(f.value("norm(data) > 0"), 1.0);
  ASSERT_TRUE(f.eval("sort(data)"));
  const calc::ValueList* sorted = f.context.workspace.listAt(f.result.resultValue.payload.handle);
  ASSERT_NE(sorted, nullptr);
  ASSERT_EQ(sorted->length, calc::kMaxListLength);
  EXPECT_DOUBLE_EQ(sorted->values()[0].payload.real, 1.0);
  EXPECT_DOUBLE_EQ(sorted->values()[calc::kMaxListLength - 1].payload.real, 999.0);
  ASSERT_TRUE(f.eval("dot(data, data)"));
  EXPECT_DOUBLE_EQ(f.result.value, 332833500.0);
  ASSERT_TRUE(f.eval("linreg(data, data)"));
  const calc::ValueList* regression = f.context.workspace.listAt(f.result.resultValue.payload.handle);
  ASSERT_NE(regression, nullptr);
  ASSERT_EQ(regression->length, 2);
  EXPECT_NEAR(regression->values()[0].payload.real, 1.0, 1e-9);
  EXPECT_NEAR(regression->values()[1].payload.real, 0.0, 1e-6);

  // Matrices reach the 99-dimension cap without large stack scratch.
  ASSERT_TRUE(f.eval("identity(99)"));
  ASSERT_EQ(f.result.resultValue.kind, calc::ValueKind::Matrix);
  const calc::ValueMatrix* identity = f.context.workspace.matrixAt(f.result.resultValue.payload.handle);
  ASSERT_NE(identity, nullptr);
  EXPECT_EQ(identity->rows, calc::kMaxMatrixDim);
  EXPECT_EQ(identity->cols, calc::kMaxMatrixDim);
  EXPECT_DOUBLE_EQ(f.value("trace(identity(20))"), 20.0);
  EXPECT_DOUBLE_EQ(f.value("det(identity(20))"), 1.0);
  ASSERT_TRUE(f.eval("rref(identity(20))"));
  ASSERT_EQ(f.result.resultValue.kind, calc::ValueKind::Matrix);
  ASSERT_TRUE(f.eval("A = identity(20)"));
  EXPECT_DOUBLE_EQ(f.value("trace(A*A)"), 20.0);
}

TEST(CalcStorageFormat, LongHistoryEntriesRoundTrip) {
  calc::HistoryEntry source{};
  for (int i = 0; i < calc::kMaxExprBytes - 1; ++i) source.expression[i] = static_cast<char>('a' + (i % 26));
  for (int i = 0; i < calc::kHistoryResultBytes - 1; ++i) source.result[i] = static_cast<char>('0' + (i % 10));
  std::string text = "CALC1\n";
  text += source.expression;
  text += '\t';
  text += source.result;
  text += '\n';
  calc::HistoryEntry parsed{};
  ASSERT_EQ(calc::parseHistoryText(text.c_str(), text.size(), &parsed, 1), 1);
  EXPECT_STREQ(parsed.expression, source.expression);
  EXPECT_STREQ(parsed.result, source.result);
}

TEST(CalcCasSymbolic, SimplifyExpandFactorDiffIntegrate) {
  CalcFixture f;
  EXPECT_EQ(formatResult(f, "simplify(x + 0)"), "x");
  EXPECT_EQ(formatResult(f, "simplify(x * 1)"), "x");
  EXPECT_EQ(formatResult(f, "simplify(x - x)"), "0");
  EXPECT_EQ(formatResult(f, "simplify(2*x + 3*x)"), "5*x");
  EXPECT_EQ(formatResult(f, "expand((x + 1)^2)"), "x^2 + 2*x + 1");
  const std::string factored = formatResult(f, "factor(x^2 - 1)");
  EXPECT_NE(factored.find("x - 1"), std::string::npos) << factored;
  EXPECT_NE(factored.find("x + 1"), std::string::npos) << factored;
  const std::string derivative = formatResult(f, "diff(x^3 + 2*x, x)");
  EXPECT_EQ(derivative, "3*x^2 + 2");
  EXPECT_EQ(formatResult(f, "diff(sin(x), x)"), "cos(x)");
  const std::string integral = formatResult(f, "integrate(x^2, x)");
  EXPECT_NE(integral.find("1/3"), std::string::npos) << integral;
  EXPECT_NE(integral.find("x^3"), std::string::npos) << integral;
  const std::string sinIntegral = formatResult(f, "integrate(sin(2*x), x)");
  EXPECT_NE(sinIntegral.find("cos(2*x)"), std::string::npos) << sinIntegral;
  EXPECT_EQ(f.error("integrate(exp(x^2), x)"), calc::CalcError::Unsupported);
  EXPECT_EQ(formatResult(f, "simplify((x^2 - 1)/(x - 1))"), "x + 1");
  EXPECT_NE(formatResult(f, "diff(log(x), x)").find("x"), std::string::npos);
  EXPECT_NE(formatResult(f, "diff(tanh(x), x)").find("tanh(x)"), std::string::npos);
  EXPECT_NE(formatResult(f, "diff(sec(x), x)").find("sec(x)"), std::string::npos);
  EXPECT_EQ(formatResult(f, "integrate(1/(x^2 + 1), x)"), "atan(x)");
  EXPECT_EQ(formatResult(f, "integrate(1/sqrt(1 - x^2), x)"), "asin(x)");
  const std::string logIntegral = formatResult(f, "integrate(ln(x), x)");
  EXPECT_NE(logIntegral.find("ln(x)"), std::string::npos) << logIntegral;
  EXPECT_NE(logIntegral.find("x"), std::string::npos) << logIntegral;
}

}  // namespace
