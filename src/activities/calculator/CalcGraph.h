#pragma once

#include <cstdint>

#include "CalcEngine.h"

namespace calc {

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

// Accepts a bare expression as y(x), or explicit y = f(x) / x = g(y)
// assignments. Other assignments and solve statements are rejected.
bool graphCurveMode(const ParsedStatement& statement, GraphCurveMode& mode, CalcError& error);

bool windowValid(const GraphWindow& window);
void panWindow(GraphWindow& window, double dxFraction, double dyFraction);
// factor < 1 zooms in; factor > 1 zooms out.
void zoomWindow(GraphWindow& window, double factor);
double niceGridStep(double span);

bool clipSegment(double x0, double y0, double x1, double y1, double xmin, double xmax, double ymin, double ymax,
                 double& ox0, double& oy0, double& ox1, double& oy1);

int splitGraphExpressions(const char* text, int length, GraphExprSpan* out, int maxOut);

enum class GraphEvalStatus : uint8_t { Ok = 0, Undefined, Fatal };

bool evaluateGraphExpression(const Ast& ast, uint8_t nodeIndex, EvalContext& context, uint32_t xSymbol, double x,
                             double& y, GraphEvalStatus& status, ErrorInfo& error);

}  // namespace calc
