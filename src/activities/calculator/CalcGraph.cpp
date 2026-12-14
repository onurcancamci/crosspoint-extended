#include "CalcGraph.h"

#include <cmath>

namespace calc {

bool windowValid(const GraphWindow& window) {
  return std::isfinite(window.xmin) && std::isfinite(window.xmax) && std::isfinite(window.ymin) &&
         std::isfinite(window.ymax) && window.xmin < window.xmax && window.ymin < window.ymax;
}

void panWindow(GraphWindow& window, const double dxFraction, const double dyFraction) {
  if (!windowValid(window)) return;
  const double xSpan = window.xmax - window.xmin;
  const double ySpan = window.ymax - window.ymin;
  const double dx = xSpan * dxFraction;
  const double dy = ySpan * dyFraction;
  window.xmin += dx;
  window.xmax += dx;
  window.ymin += dy;
  window.ymax += dy;
}

void zoomWindow(GraphWindow& window, const double factor) {
  if (!windowValid(window) || !std::isfinite(factor) || factor <= 0.0) return;
  const double cx = (window.xmin + window.xmax) * 0.5;
  const double cy = (window.ymin + window.ymax) * 0.5;
  const double halfX = (window.xmax - window.xmin) * 0.5 * factor;
  const double halfY = (window.ymax - window.ymin) * 0.5 * factor;
  window.xmin = cx - halfX;
  window.xmax = cx + halfX;
  window.ymin = cy - halfY;
  window.ymax = cy + halfY;
}

double niceGridStep(const double span) {
  if (!(span > 0.0) || !std::isfinite(span)) return 1.0;
  const double raw = span / 6.0;
  const double magnitude = std::pow(10.0, std::floor(std::log10(raw)));
  const double normalized = raw / magnitude;
  const double nice = normalized <= 1.0 ? 1.0 : (normalized <= 2.0 ? 2.0 : (normalized <= 5.0 ? 5.0 : 10.0));
  return nice * magnitude;
}

bool clipSegment(double x0, double y0, double x1, double y1, const double xmin, const double xmax, const double ymin,
                 const double ymax, double& ox0, double& oy0, double& ox1, double& oy1) {
  double t0 = 0.0;
  double t1 = 1.0;
  const double dx = x1 - x0;
  const double dy = y1 - y0;
  const auto clip = [&t0, &t1](const double p, const double q) {
    if (p == 0.0) return q >= 0.0;
    const double r = q / p;
    if (p < 0.0) {
      if (r > t1) return false;
      if (r > t0) t0 = r;
    } else {
      if (r < t0) return false;
      if (r < t1) t1 = r;
    }
    return true;
  };
  if (!clip(-dx, x0 - xmin) || !clip(dx, xmax - x0) || !clip(-dy, y0 - ymin) || !clip(dy, ymax - y0)) return false;
  ox0 = x0 + t0 * dx;
  oy0 = y0 + t0 * dy;
  ox1 = x0 + t1 * dx;
  oy1 = y0 + t1 * dy;
  return true;
}

bool graphCurveMode(const ParsedStatement& statement, GraphCurveMode& mode, CalcError& error) {
  error = CalcError::None;
  switch (statement.kind) {
    case StatementKind::Expression:
      mode = GraphCurveMode::YOfX;
      return true;
    case StatementKind::Assignment:
      if (statement.assignSymbol == static_cast<uint32_t>('y')) {
        mode = GraphCurveMode::YOfX;
        return true;
      }
      if (statement.assignSymbol == static_cast<uint32_t>('x')) {
        mode = GraphCurveMode::XOfY;
        return true;
      }
      error = CalcError::InvalidVariable;
      return false;
    case StatementKind::Solve:
      error = CalcError::Syntax;
      return false;
  }
  error = CalcError::Syntax;
  return false;
}

int splitGraphExpressions(const char* text, const int length, GraphExprSpan* out, const int maxOut) {
  if (text == nullptr || length <= 0 || out == nullptr || maxOut <= 0) return 0;
  int count = 0;
  int start = 0;
  while (start < length && count < maxOut) {
    int end = start;
    while (end < length && text[end] != ';') ++end;
    int first = start;
    int last = end;
    while (first < last && (text[first] == ' ' || text[first] == '\t')) ++first;
    while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t')) --last;
    if (last > first) {
      out[count].start = first;
      out[count].length = last - first;
      ++count;
    }
    if (end >= length) break;
    start = end + 1;
  }
  return count;
}

bool evaluateGraphExpression(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, const uint32_t xSymbol,
                             const double x, double& y, GraphEvalStatus& status, ErrorInfo& error) {
  if (nodeIndex >= ast.count) {
    error = ErrorInfo{CalcError::Syntax, -1};
    status = GraphEvalStatus::Fatal;
    return false;
  }
  if (ast.nodes[nodeIndex].kind == NodeKind::Relation) {
    error = ErrorInfo{CalcError::RelationNotAllowed, ast.nodes[nodeIndex].position};
    status = GraphEvalStatus::Fatal;
    return false;
  }
  int slot = -1;
  for (int i = 0; i < context.variableCount; ++i) {
    if (context.variables[i].symbol == xSymbol) {
      slot = i;
      break;
    }
  }
  bool added = false;
  double saved = 0.0;
  if (slot < 0) {
    if (context.variableCount >= kMaxVariables) {
      error = ErrorInfo{CalcError::TooManyVariables, -1};
      status = GraphEvalStatus::Fatal;
      return false;
    }
    slot = context.variableCount++;
    context.variables[slot].symbol = xSymbol;
    context.variables[slot].value = 0.0;
    added = true;
  } else {
    saved = context.variables[slot].value;
  }
  context.variables[slot].value = x;
  ErrorInfo localError;
  const bool ok = evaluateNode(ast, nodeIndex, context, y, localError);
  if (added) {
    --context.variableCount;
  } else {
    context.variables[slot].value = saved;
  }
  if (!ok) {
    error = localError;
    status = (localError.code == CalcError::Domain || localError.code == CalcError::DivisionByZero ||
              localError.code == CalcError::Overflow)
                 ? GraphEvalStatus::Undefined
                 : GraphEvalStatus::Fatal;
    return false;
  }
  if (!std::isfinite(y)) {
    status = GraphEvalStatus::Undefined;
    return false;
  }
  status = GraphEvalStatus::Ok;
  return true;
}

}  // namespace calc
