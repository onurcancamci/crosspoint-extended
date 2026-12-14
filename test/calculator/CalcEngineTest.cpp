#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <string>

#include "CalcEngine.h"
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
  const char* vars = "abcdfghijklmnopqrstuvwxyzABCDE";
  for (int i = 0; i < calc::kMaxVariables; ++i) {
    char expr[8];
    expr[0] = vars[i];
    expr[1] = '=';
    expr[2] = '1';
    expr[3] = '\0';
    ASSERT_TRUE(f.eval(expr)) << i;
  }
  EXPECT_EQ(f.error("Z = 1"), calc::CalcError::TooManyVariables);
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
  EXPECT_EQ(f.error("sqrt(-1)"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("ln(0)"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("log(-1)"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("asin(2)"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("tan(90)"), calc::CalcError::Domain);
  EXPECT_EQ(f.error("0^-1"), calc::CalcError::DivisionByZero);
  EXPECT_EQ(f.error("(-8)^0.5"), calc::CalcError::Domain);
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
  EXPECT_EQ(f.error("solve(x, x, 1)"), calc::CalcError::ArgumentCount);
  EXPECT_EQ(f.error("solve(x < 1, x)"), calc::CalcError::RelationNotAllowed);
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
  calc::GraphExprSpan spans[3];
  const int count = calc::splitGraphExpressions(text, static_cast<int>(std::strlen(text)), spans, 3);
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
  EXPECT_EQ(f.error("solve(x*y = 6; x + y = 5)"), calc::CalcError::NotLinear);
  EXPECT_EQ(f.error("solve(x + y = 2; 2x + 2y = 4)"), calc::CalcError::SingularSystem);
  EXPECT_EQ(f.error("solve(x + y = 1; z = 2)"), calc::CalcError::InvalidSystem);
  EXPECT_EQ(f.error("solve(x = 1; y + 1)"), calc::CalcError::InvalidVariable);
  EXPECT_EQ(f.error("solve(a + 5b = 10; 10a + b = 51;)"), calc::CalcError::Syntax);
}

}  // namespace
