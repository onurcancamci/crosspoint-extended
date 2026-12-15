#include "CalcGraph.h"

#include <cmath>
#include <cstring>

#include "CalcEval.h"
#include "CalcParser.h"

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

void zoomWindowX(GraphWindow& window, const double factor) {
  if (!windowValid(window) || !std::isfinite(factor) || factor <= 0.0) return;
  const double cx = (window.xmin + window.xmax) * 0.5;
  const double halfX = (window.xmax - window.xmin) * 0.5 * factor;
  window.xmin = cx - halfX;
  window.xmax = cx + halfX;
}

void zoomWindowY(GraphWindow& window, const double factor) {
  if (!windowValid(window) || !std::isfinite(factor) || factor <= 0.0) return;
  const double cy = (window.ymin + window.ymax) * 0.5;
  const double halfY = (window.ymax - window.ymin) * 0.5 * factor;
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
  Value saved;
  if (slot < 0) {
    if (context.variableCount >= kMaxVariables) {
      error = ErrorInfo{CalcError::TooManyVariables, -1};
      status = GraphEvalStatus::Fatal;
      return false;
    }
    slot = context.variableCount++;
    context.variables[slot] = Variable{};
    context.variables[slot].symbol = xSymbol;
    context.variables[slot].value = Value::real(0.0);
    added = true;
  } else {
    saved = context.variables[slot].value;
  }
  context.variables[slot].value = Value::real(x);
  ErrorInfo localError;
  Value evaluated;
  const bool ok = evaluateValueNode(ast, nodeIndex, context, evaluated, localError);
  if (added) {
    --context.variableCount;
  } else {
    context.variables[slot].value = saved;
  }
  if (ok) {
    CalcError scalarError = CalcError::None;
    if (!scalarToDouble(evaluated, y, scalarError)) {
      error = localError;
      status = GraphEvalStatus::Undefined;
      return false;
    }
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

namespace {

bool isIdentifierChar(const char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

void trimSpan(const char* text, int& start, int& length) {
  while (length > 0 && (text[start] == ' ' || text[start] == '\t')) {
    ++start;
    --length;
  }
  while (length > 0 && (text[start + length - 1] == ' ' || text[start + length - 1] == '\t')) --length;
}

int findTopLevelChar(const char* text, const int length, const char target, const int start = 0) {
  int parenDepth = 0;
  int braceDepth = 0;
  int bracketDepth = 0;
  for (int i = start; i < length; ++i) {
    const char c = text[i];
    if (c == '(') ++parenDepth;
    if (c == ')') --parenDepth;
    if (c == '{') ++braceDepth;
    if (c == '}') --braceDepth;
    if (c == '[') ++bracketDepth;
    if (c == ']') --bracketDepth;
    if (parenDepth == 0 && braceDepth == 0 && bracketDepth == 0 && c == target) return i;
  }
  return -1;
}

bool evalAtXY(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, const uint32_t xSymbol, const double x,
              const uint32_t ySymbol, const double y, double& out, GraphEvalStatus& status, ErrorInfo& error) {
  struct Saved {
    int slot = -1;
    bool added = false;
    Value value;
  } saved[2];
  const uint32_t symbols[2] = {xSymbol, ySymbol};
  const double values[2] = {x, y};
  for (int i = 0; i < 2; ++i) {
    int slot = -1;
    for (int j = 0; j < context.variableCount; ++j) {
      if (context.variables[j].symbol == symbols[i] && context.variables[j].name[0] == '\0') {
        slot = j;
        break;
      }
    }
    for (int j = 0; j < context.variableCount && slot < 0; ++j) {
      if (context.variables[j].symbol == symbols[i]) {
        slot = j;
        break;
      }
    }
    if (slot < 0) {
      if (context.variableCount >= kMaxVariables) {
        error = ErrorInfo{CalcError::TooManyVariables, -1};
        status = GraphEvalStatus::Fatal;
        for (int j = i - 1; j >= 0; --j) {
          if (saved[j].added && saved[j].slot == context.variableCount - 1)
            --context.variableCount;
          else if (!saved[j].added)
            context.variables[saved[j].slot].value = saved[j].value;
        }
        return false;
      }
      slot = context.variableCount++;
      context.variables[slot] = Variable{};
      context.variables[slot].symbol = symbols[i];
      context.variables[slot].value = Value::real(values[i]);
      saved[i].slot = slot;
      saved[i].added = true;
    } else {
      saved[i].slot = slot;
      saved[i].added = false;
      saved[i].value = context.variables[slot].value;
      context.variables[slot].value = Value::real(values[i]);
    }
  }
  ErrorInfo localError;
  Value evaluated;
  const bool ok = evaluateValueNode(ast, nodeIndex, context, evaluated, localError);
  double result = 0.0;
  if (ok) {
    CalcError scalarError = CalcError::None;
    if (!scalarToDouble(evaluated, result, scalarError)) {
      status = GraphEvalStatus::Undefined;
      error = ErrorInfo{scalarError, ast.nodes[nodeIndex].position};
    } else {
      status = GraphEvalStatus::Ok;
      out = result;
    }
  } else {
    error = localError;
    status = (localError.code == CalcError::Domain || localError.code == CalcError::DivisionByZero ||
              localError.code == CalcError::Overflow)
                 ? GraphEvalStatus::Undefined
                 : GraphEvalStatus::Fatal;
  }
  for (int i = 1; i >= 0; --i) {
    if (saved[i].slot < 0) continue;
    if (saved[i].added) {
      if (saved[i].slot == context.variableCount - 1) --context.variableCount;
    } else {
      context.variables[saved[i].slot].value = saved[i].value;
    }
  }
  return ok && status == GraphEvalStatus::Ok;
}

}  // namespace

bool classifyGraphExpression(const char* text, const int length, GraphPlotInfo& out, CalcError& error) {
  error = CalcError::None;
  out = GraphPlotInfo{};
  if (text == nullptr || length <= 0) {
    error = CalcError::Syntax;
    return false;
  }
  int start = 0;
  int spanLength = length;
  trimSpan(text, start, spanLength);
  if (spanLength <= 0) {
    error = CalcError::Syntax;
    return false;
  }
  // Sequence: seq(expr, n, start, end).
  if (spanLength > 6 && std::memcmp(text + start, "seq(", 4) == 0 && text[start + spanLength - 1] == ')') {
    int parts[4] = {};
    int partLengths[4] = {};
    int partCount = 0;
    int depth = 0;
    int partStart = start + 4;
    const int innerEnd = start + spanLength - 1;
    for (int i = start + 4; i <= innerEnd; ++i) {
      const char c = i < innerEnd ? text[i] : ',';
      if (c == '(' || c == '{' || c == '[') ++depth;
      if (c == ')' || c == '}' || c == ']') --depth;
      if (c == ',' && depth == 0) {
        if (partCount >= 4) {
          error = CalcError::Syntax;
          return false;
        }
        parts[partCount] = partStart;
        partLengths[partCount] = i - partStart;
        trimSpan(text, parts[partCount], partLengths[partCount]);
        ++partCount;
        partStart = i + 1;
      }
    }
    if (partCount != 4) {
      error = CalcError::Syntax;
      return false;
    }
    for (int p = 0; p < 4; ++p) {
      if (partLengths[p] <= 0) {
        error = CalcError::Syntax;
        return false;
      }
      out.exprStart[p] = parts[p];
      out.exprLength[p] = partLengths[p];
    }
    const int variableStart = parts[1];
    const int variableLength = partLengths[1];
    if (!((text[variableStart] >= 'a' && text[variableStart] <= 'z') ||
          (text[variableStart] >= 'A' && text[variableStart] <= 'Z') || text[variableStart] == '_')) {
      error = CalcError::Syntax;
      return false;
    }
    for (int i = 1; i < variableLength; ++i) {
      if (!isIdentifierChar(text[variableStart + i])) {
        error = CalcError::Syntax;
        return false;
      }
    }
    out.kind = GraphPlotKind::Sequence;
    out.expressionCount = 4;
    return true;
  }
  // Parametric pair: (x(t), y(t))
  if (text[start] == '(' && text[start + spanLength - 1] == ')') {
    const int comma = findTopLevelChar(text + start + 1, spanLength - 2, ',');
    if (comma >= 0) {
      int leftStart = start + 1;
      int leftLength = comma;
      trimSpan(text, leftStart, leftLength);
      int rightStart = start + 1 + comma + 1;
      int rightLength = spanLength - 2 - comma - 1;
      trimSpan(text, rightStart, rightLength);
      if (leftLength <= 0 || rightLength <= 0) {
        error = CalcError::Syntax;
        return false;
      }
      out.kind = GraphPlotKind::Parametric;
      out.expressionCount = 2;
      out.exprStart[0] = leftStart;
      out.exprLength[0] = leftLength;
      out.exprStart[1] = rightStart;
      out.exprLength[1] = rightLength;
      return true;
    }
  }
  // Inequality operators at top level.
  const char* relationNames[] = {"<=", ">=", "!=", "<", ">"};
  for (int i = 0; i < 5; ++i) {
    const int opLength = static_cast<int>(std::strlen(relationNames[i]));
    const int found = findTopLevelChar(text + start, spanLength, relationNames[i][0]);
    if (found < 0) continue;
    if (opLength == 2 && found + 1 < spanLength && text[start + found + 1] != relationNames[i][1]) continue;
    // Require relation at top level by re-searching within the span.
    int depth = 0;
    int position = -1;
    for (int k = 0; k < spanLength; ++k) {
      const char c = text[start + k];
      if (c == '(' || c == '{' || c == '[') ++depth;
      if (c == ')' || c == '}' || c == ']') --depth;
      if (depth != 0) continue;
      if (opLength == 2) {
        if (k + 1 < spanLength && text[start + k] == relationNames[i][0] &&
            text[start + k + 1] == relationNames[i][1]) {
          position = k;
          break;
        }
      } else if (c == relationNames[i][0]) {
        if (c == '<' || c == '>') {
          const char next = k + 1 < spanLength ? text[start + k + 1] : '\0';
          if (next == '=' || next == c) continue;
        }
        position = k;
        break;
      }
    }
    if (position < 0) continue;
    int leftStart = start;
    int leftLength = position;
    trimSpan(text, leftStart, leftLength);
    int rightStart = start + position + opLength;
    int rightLength = spanLength - position - opLength;
    trimSpan(text, rightStart, rightLength);
    if (leftLength <= 0 || rightLength <= 0) {
      error = CalcError::Syntax;
      return false;
    }
    out.kind = GraphPlotKind::Inequality;
    out.exprStart[0] = leftStart;
    out.exprLength[0] = leftLength;
    out.exprStart[1] = rightStart;
    out.exprLength[1] = rightLength;
    out.relationOp = static_cast<uint8_t>(i == 0   ? RelationOp::LessEqual
                                          : i == 1 ? RelationOp::GreaterEqual
                                          : i == 2 ? RelationOp::NotEqual
                                          : i == 3 ? RelationOp::Less
                                                   : RelationOp::Greater);
    return true;
  }
  // Named forms: y=..., x=..., r=..., r(theta)=...
  const int equal = findTopLevelChar(text + start, spanLength, '=');
  if (equal >= 0) {
    int leftStart = start;
    int leftLength = equal;
    trimSpan(text, leftStart, leftLength);
    int rightStart = start + equal + 1;
    int rightLength = spanLength - equal - 1;
    trimSpan(text, rightStart, rightLength);
    if (rightLength <= 0) {
      error = CalcError::Syntax;
      return false;
    }
    const bool isY = leftLength == 1 && text[leftStart] == 'y';
    const bool isX = leftLength == 1 && text[leftStart] == 'x';
    const bool isR = leftLength == 1 && text[leftStart] == 'r';
    const bool isRTheta = leftLength >= 6 && text[leftStart] == 'r' && text[leftStart + 1] == '(' && leftLength >= 2 &&
                          text[leftStart + leftLength - 1] == ')';
    if (isY || isX || isR || isRTheta) {
      out.kind = isY ? GraphPlotKind::FunctionY : (isX ? GraphPlotKind::FunctionX : GraphPlotKind::Polar);
      out.exprStart[0] = rightStart;
      out.exprLength[0] = rightLength;
      return true;
    }
    out.kind = GraphPlotKind::Implicit;
    out.expressionCount = 2;
    out.exprStart[0] = leftStart;
    out.exprLength[0] = leftLength;
    out.exprStart[1] = rightStart;
    out.exprLength[1] = rightLength;
    return true;
  }
  out.kind = GraphPlotKind::FunctionY;
  out.exprStart[0] = start;
  out.exprLength[0] = spanLength;
  return true;
}

bool evaluateGraphRelation(const Ast& ast, const uint8_t leftNode, const uint8_t rightNode, EvalContext& context,
                           const uint32_t xSymbol, const double x, const uint32_t ySymbol, const double y,
                           double& difference, bool& defined, ErrorInfo& error) {
  GraphEvalStatus status = GraphEvalStatus::Ok;
  double left = 0.0;
  double right = 0.0;
  defined = false;
  if (!evalAtXY(ast, leftNode, context, xSymbol, x, ySymbol, y, left, status, error)) return false;
  if (!evalAtXY(ast, rightNode, context, xSymbol, x, ySymbol, y, right, status, error)) return false;
  difference = left - right;
  defined = true;
  return true;
}

bool analyzeFunctionGraph(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, const GraphWindow& window,
                          GraphAnalysisResult& out, ErrorInfo& error) {
  out = GraphAnalysisResult{};
  if (!windowValid(window)) {
    error = ErrorInfo{CalcError::Domain, -1};
    return false;
  }
  const int sampleCount = 256;
  bool prevValid = false;
  double prevX = 0.0;
  double prevY = 0.0;
  double maxAbs = 0.0;
  double minAbsX = 0.0;
  double minAbsY = 0.0;
  bool haveMin = false;
  for (int i = 0; i <= sampleCount; ++i) {
    const double x = window.xmin + (window.xmax - window.xmin) * static_cast<double>(i) / sampleCount;
    double y = 0.0;
    GraphEvalStatus status = GraphEvalStatus::Ok;
    ErrorInfo localError;
    if (!evaluateGraphExpression(ast, nodeIndex, context, static_cast<uint32_t>('x'), x, y, status, localError)) {
      prevValid = false;
      continue;
    }
    maxAbs = std::fmax(maxAbs, std::fabs(y));
    if (std::fabs(y) <= 1e-9) {
      if (out.rootCount < kMaxSolveRoots) out.roots[out.rootCount++] = x;
    } else if (prevValid && ((prevY < 0.0 && y > 0.0) || (prevY > 0.0 && y < 0.0))) {
      double a = prevX;
      double b = x;
      double fa = prevY;
      for (int iter = 0; iter < 60; ++iter) {
        const double mid = 0.5 * (a + b);
        double fm = 0.0;
        GraphEvalStatus midStatus = GraphEvalStatus::Ok;
        ErrorInfo midError;
        if (!evaluateGraphExpression(ast, nodeIndex, context, static_cast<uint32_t>('x'), mid, fm, midStatus,
                                     midError)) {
          break;
        }
        if (std::fabs(fm) <= 1e-10) {
          a = b = mid;
          break;
        }
        if ((fa < 0.0) != (fm < 0.0)) {
          b = mid;
        } else {
          a = mid;
          fa = fm;
        }
      }
      if (out.rootCount < kMaxSolveRoots) out.roots[out.rootCount++] = 0.5 * (a + b);
    }
    if (!haveMin || std::fabs(y) < minAbsY) {
      haveMin = true;
      minAbsX = x;
      minAbsY = std::fabs(y);
    }
    prevValid = true;
    prevX = x;
    prevY = y;
  }
  // Sampled extrema via local monotonic changes.
  double prevPrevY = 0.0;
  bool prevPrevValid = false;
  double prevPrevX = 0.0;
  prevValid = false;
  for (int i = 0; i <= sampleCount; ++i) {
    const double x = window.xmin + (window.xmax - window.xmin) * static_cast<double>(i) / sampleCount;
    double y = 0.0;
    GraphEvalStatus status = GraphEvalStatus::Ok;
    ErrorInfo localError;
    if (!evaluateGraphExpression(ast, nodeIndex, context, static_cast<uint32_t>('x'), x, y, status, localError)) {
      prevValid = false;
      prevPrevValid = false;
      continue;
    }
    if (prevPrevValid && prevValid) {
      const bool maximum = prevY > prevPrevY && prevY > y;
      const bool minimum = prevY < prevPrevY && prevY < y;
      if ((maximum || minimum) && out.extremumCount < kMaxSolveRoots) {
        out.extremaX[out.extremumCount] = prevX;
        out.extremaY[out.extremumCount] = prevY;
        ++out.extremumCount;
      }
    }
    prevPrevX = prevX;
    prevPrevY = prevY;
    prevPrevValid = prevValid;
    prevX = x;
    prevY = y;
    prevValid = true;
  }
  (void)prevPrevX;
  (void)maxAbs;
  // Adaptive Simpson integration over the window.
  double fa = 0.0;
  double fm = 0.0;
  double fb = 0.0;
  GraphEvalStatus status = GraphEvalStatus::Ok;
  const bool endpointsOk =
      evaluateGraphExpression(ast, nodeIndex, context, static_cast<uint32_t>('x'), window.xmin, fa, status, error) &&
      evaluateGraphExpression(ast, nodeIndex, context, static_cast<uint32_t>('x'), 0.5 * (window.xmin + window.xmax),
                              fm, status, error) &&
      evaluateGraphExpression(ast, nodeIndex, context, static_cast<uint32_t>('x'), window.xmax, fb, status, error);
  if (endpointsOk) {
    struct Integrator {
      const Ast& ast;
      uint8_t nodeIndex;
      EvalContext& context;
      bool ok = true;
      ErrorInfo error;
      double simpson(double a, double b, double fa, double fm, double fb, double tolerance, int depth) {
        const double mid = 0.5 * (a + b);
        double flm = 0.0;
        double frm = 0.0;
        GraphEvalStatus status = GraphEvalStatus::Ok;
        ErrorInfo localError;
        if (!evaluateGraphExpression(ast, nodeIndex, context, static_cast<uint32_t>('x'), 0.5 * (a + mid), flm, status,
                                     localError) ||
            !evaluateGraphExpression(ast, nodeIndex, context, static_cast<uint32_t>('x'), 0.5 * (mid + b), frm, status,
                                     localError)) {
          ok = false;
          return 0.0;
        }
        const double whole = (b - a) * (fa + 4.0 * fm + fb) / 6.0;
        const double left = (mid - a) * (fa + 4.0 * flm + fm) / 6.0;
        const double right = (b - mid) * (fm + 4.0 * frm + fb) / 6.0;
        const double delta = left + right - whole;
        if (depth <= 0 || std::fabs(delta) <= 15.0 * tolerance) return left + right + delta / 15.0;
        const double leftValue = simpson(a, mid, fa, flm, fm, tolerance * 0.5, depth - 1);
        if (!ok) return 0.0;
        const double rightValue = simpson(mid, b, fm, frm, fb, tolerance * 0.5, depth - 1);
        return leftValue + rightValue;
      }
    } integrator{ast, nodeIndex, context};
    const double tolerance = 1e-8 * (1.0 + std::fabs(window.xmax - window.xmin));
    out.integral = integrator.simpson(window.xmin, window.xmax, fa, fm, fb, tolerance, 10);
    out.hasIntegral = integrator.ok;
  } else {
    error = ErrorInfo{};
  }
  return true;
}

bool findFunctionIntersections(const Ast& astA, const uint8_t rootA, const Ast& astB, const uint8_t rootB,
                               EvalContext& context, const GraphWindow& window, GraphIntersectionResult& out,
                               ErrorInfo& error) {
  out = GraphIntersectionResult{};
  if (!windowValid(window)) {
    error = ErrorInfo{CalcError::Domain, -1};
    return false;
  }
  const int samples = 256;
  bool prevValid = false;
  double prevX = 0.0;
  double prevDiff = 0.0;
  auto evaluateBoth = [&](const double x, double& difference, double& valueA) {
    double a = 0.0;
    double b = 0.0;
    GraphEvalStatus status = GraphEvalStatus::Ok;
    ErrorInfo localError;
    if (!evaluateGraphExpression(astA, rootA, context, static_cast<uint32_t>('x'), x, a, status, localError) ||
        !evaluateGraphExpression(astB, rootB, context, static_cast<uint32_t>('x'), x, b, status, localError)) {
      return false;
    }
    difference = a - b;
    valueA = a;
    return std::isfinite(difference) && std::isfinite(valueA);
  };
  auto addPoint = [&](const double x, const double y) {
    if (out.count >= kMaxSolveRoots) return;
    for (int i = 0; i < out.count; ++i) {
      if (std::fabs(out.x[i] - x) <= 1e-6 * (1.0 + std::fabs(x))) return;
    }
    out.x[out.count] = x;
    out.y[out.count] = y;
    ++out.count;
  };
  for (int i = 0; i <= samples; ++i) {
    const double x = window.xmin + (window.xmax - window.xmin) * static_cast<double>(i) / samples;
    double difference = 0.0;
    double valueA = 0.0;
    if (!evaluateBoth(x, difference, valueA)) {
      prevValid = false;
      continue;
    }
    if (std::fabs(difference) <= 1e-9) addPoint(x, valueA);
    if (prevValid && ((prevDiff < 0.0 && difference > 0.0) || (prevDiff > 0.0 && difference < 0.0))) {
      double left = prevX;
      double right = x;
      double leftDiff = prevDiff;
      for (int iter = 0; iter < 60; ++iter) {
        const double mid = 0.5 * (left + right);
        double midDiff = 0.0;
        double midValue = 0.0;
        if (!evaluateBoth(mid, midDiff, midValue)) break;
        if (std::fabs(midDiff) <= 1e-10 || right - left <= 1e-12 * (1.0 + std::fabs(mid))) {
          left = right = mid;
          break;
        }
        if ((leftDiff < 0.0) != (midDiff < 0.0)) {
          right = mid;
        } else {
          left = mid;
          leftDiff = midDiff;
        }
      }
      const double root = 0.5 * (left + right);
      double diff = 0.0;
      double rootValue = 0.0;
      if (evaluateBoth(root, diff, rootValue)) addPoint(root, rootValue);
    }
    prevValid = true;
    prevX = x;
    prevDiff = difference;
  }
  error = ErrorInfo{};
  return true;
}

bool sampleGraphFunction(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, const GraphWindow& window,
                         const int row, const int rowCount, GraphSampleRow& out, ErrorInfo& error) {
  out = GraphSampleRow{};
  if (!windowValid(window) || rowCount <= 0 || row < 0 || row >= rowCount) {
    error = ErrorInfo{CalcError::Domain, -1};
    return false;
  }
  const double x = window.xmin + (window.xmax - window.xmin) * static_cast<double>(row) /
                                     static_cast<double>(rowCount > 1 ? rowCount - 1 : 1);
  double y = 0.0;
  GraphEvalStatus status = GraphEvalStatus::Ok;
  out.x = x;
  if (!evaluateGraphExpression(ast, nodeIndex, context, static_cast<uint32_t>('x'), x, y, status, error)) {
    out.valid = false;
    return false;
  }
  out.y = y;
  out.valid = true;
  return true;
}

bool evaluateGraphExpressionNamed(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, const char* variable,
                                  const int variableLength, const double value, double& y, GraphEvalStatus& status,
                                  ErrorInfo& error) {
  if (nodeIndex >= ast.count || variable == nullptr || variableLength <= 0) {
    error = ErrorInfo{CalcError::Syntax, -1};
    status = GraphEvalStatus::Fatal;
    return false;
  }
  Variable* existing = context.findVariable(variable, variableLength, 0);
  int slot = -1;
  bool added = false;
  Value saved;
  if (existing != nullptr) {
    slot = static_cast<int>(existing - context.variables);
    saved = existing->value;
    existing->value = Value::real(value);
  } else {
    if (context.variableCount >= kMaxVariables) {
      error = ErrorInfo{CalcError::TooManyVariables, -1};
      status = GraphEvalStatus::Fatal;
      return false;
    }
    slot = context.variableCount++;
    Variable& entry = context.variables[slot];
    entry = Variable{};
    const int length = variableLength < kMaxNameLength ? variableLength : kMaxNameLength;
    std::memcpy(entry.name, variable, static_cast<size_t>(length));
    entry.name[length] = '\0';
    entry.value = Value::real(value);
    added = true;
  }
  ErrorInfo localError;
  Value evaluated;
  const bool ok = evaluateValueNode(ast, nodeIndex, context, evaluated, localError);
  if (added) {
    --context.variableCount;
  } else {
    context.variables[slot].value = saved;
  }
  if (ok) {
    CalcError scalarError = CalcError::None;
    if (!scalarToDouble(evaluated, y, scalarError)) {
      error = ErrorInfo{scalarError, ast.nodes[nodeIndex].position};
      status = GraphEvalStatus::Undefined;
      return false;
    }
    if (!std::isfinite(y)) {
      status = GraphEvalStatus::Undefined;
      return false;
    }
  } else {
    error = localError;
    status = (localError.code == CalcError::Domain || localError.code == CalcError::DivisionByZero ||
              localError.code == CalcError::Overflow)
                 ? GraphEvalStatus::Undefined
                 : GraphEvalStatus::Fatal;
    return false;
  }
  status = GraphEvalStatus::Ok;
  return true;
}

}  // namespace calc
