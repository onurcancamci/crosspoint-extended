#pragma once

#include <cstdint>

#include "CalcEngine.h"

namespace calc {

constexpr int kMaxGraphCurves = 10;

struct GraphWindow {
  double xmin = -6.0;
  double xmax = 6.0;
  double ymin = -4.0;
  double ymax = 4.0;
};

struct GraphExprSpan {
  int start = 0;
  int length = 0;
};

enum class GraphCurveMode : uint8_t { YOfX = 0, XOfY = 1 };

enum class GraphPlotKind : uint8_t {
  FunctionY = 0,
  FunctionX,
  Parametric,
  Polar,
  Implicit,
  Inequality,
  Sequence,
};

struct GraphPlotInfo {
  GraphPlotKind kind = GraphPlotKind::FunctionY;
  int exprStart[4] = {0, 0, 0, 0};
  int exprLength[4] = {0, 0, 0, 0};
  int expressionCount = 1;
  uint8_t relationOp = 0;
};

// Classifies a single graph expression segment (without surrounding ';').
// Spans point into `text` and can be parsed independently.
bool classifyGraphExpression(const char* text, int length, GraphPlotInfo& out, CalcError& error);

struct GraphSampleRow {
  double x = 0.0;
  double y = 0.0;
  bool valid = false;
};

struct GraphIntersectionResult {
  int count = 0;
  double x[kMaxSolveRoots] = {};
  double y[kMaxSolveRoots] = {};
};

struct GraphAnalysisResult {
  int rootCount = 0;
  double roots[kMaxSolveRoots] = {};
  int extremumCount = 0;
  double extremaX[kMaxSolveRoots] = {};
  double extremaY[kMaxSolveRoots] = {};
  bool hasIntegral = false;
  double integral = 0.0;
};

// Numerically analyses y = f(x) over the current window using the already
// parsed AST: roots, sampled extrema, and the definite integral over [xmin,xmax].
bool analyzeFunctionGraph(const Ast& ast, uint8_t nodeIndex, EvalContext& context, const GraphWindow& window,
                          GraphAnalysisResult& out, ErrorInfo& error);

bool findFunctionIntersections(const Ast& astA, uint8_t rootA, const Ast& astB, uint8_t rootB, EvalContext& context,
                               const GraphWindow& window, GraphIntersectionResult& out, ErrorInfo& error);

bool sampleGraphFunction(const Ast& ast, uint8_t nodeIndex, EvalContext& context, const GraphWindow& window, int row,
                         int rowCount, GraphSampleRow& out, ErrorInfo& error);

// Samples an implicit relation f(x,y) = 0 or inequality at a grid point.
bool evaluateGraphRelation(const Ast& ast, uint8_t leftNode, uint8_t rightNode, EvalContext& context, uint32_t xSymbol,
                           double x, uint32_t ySymbol, double y, double& difference, bool& defined, ErrorInfo& error);

// Accepts a bare expression as y(x), or explicit y = f(x) / x = g(y)
// assignments. Other assignments and solve statements are rejected.
bool graphCurveMode(const ParsedStatement& statement, GraphCurveMode& mode, CalcError& error);

bool windowValid(const GraphWindow& window);
void panWindow(GraphWindow& window, double dxFraction, double dyFraction);
// factor < 1 zooms in; factor > 1 zooms out.
void zoomWindow(GraphWindow& window, double factor);
void zoomWindowX(GraphWindow& window, double factor);
void zoomWindowY(GraphWindow& window, double factor);
double niceGridStep(double span);

bool clipSegment(double x0, double y0, double x1, double y1, double xmin, double xmax, double ymin, double ymax,
                 double& ox0, double& oy0, double& ox1, double& oy1);

int splitGraphExpressions(const char* text, int length, GraphExprSpan* out, int maxOut);

enum class GraphEvalStatus : uint8_t { Ok = 0, Undefined, Fatal };

bool evaluateGraphExpression(const Ast& ast, uint8_t nodeIndex, EvalContext& context, uint32_t xSymbol, double x,
                             double& y, GraphEvalStatus& status, ErrorInfo& error);

bool evaluateGraphExpressionNamed(const Ast& ast, uint8_t nodeIndex, EvalContext& context, const char* variable,
                                  int variableLength, double value, double& y, GraphEvalStatus& status,
                                  ErrorInfo& error);

}  // namespace calc
