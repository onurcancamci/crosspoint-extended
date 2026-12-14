#include "CalcSolver.h"

#include <cmath>

namespace calc {
namespace {

constexpr int kSampleCount = 512;
constexpr double kZeroTolerance = 1e-9;
constexpr double kRootTolerance = 1e-6;
constexpr double kDefaultLo = -10.0;
constexpr double kDefaultHi = 10.0;

enum class SampleStatus : uint8_t { Ok = 0, Undefined, Fatal };

bool evaluateAt(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, const uint32_t symbol, const double x,
                double& out, ErrorInfo& error, SampleStatus& status) {
  int slot = -1;
  for (int i = 0; i < context.variableCount; ++i) {
    if (context.variables[i].symbol == symbol) {
      slot = i;
      break;
    }
  }
  bool added = false;
  double saved = 0.0;
  if (slot < 0) {
    if (context.variableCount >= kMaxVariables) {
      error = ErrorInfo{CalcError::TooManyVariables, -1};
      status = SampleStatus::Fatal;
      return false;
    }
    slot = context.variableCount++;
    context.variables[slot].symbol = symbol;
    context.variables[slot].value = 0.0;
    added = true;
  } else {
    saved = context.variables[slot].value;
  }
  context.variables[slot].value = x;

  ErrorInfo localError;
  bool ok = false;
  const Node& node = ast.nodes[nodeIndex];
  if (node.kind == NodeKind::Relation) {
    if (node.op != static_cast<uint8_t>(RelationOp::Equal)) {
      localError = ErrorInfo{CalcError::RelationNotAllowed, node.position};
      ok = false;
    } else {
      double lhs = 0.0;
      double rhs = 0.0;
      if (evaluateNode(ast, node.a, context, lhs, localError) && evaluateNode(ast, node.b, context, rhs, localError)) {
        out = lhs - rhs;
        ok = true;
      }
    }
  } else {
    ok = evaluateNode(ast, nodeIndex, context, out, localError);
  }

  if (added) {
    --context.variableCount;
  } else {
    context.variables[slot].value = saved;
  }
  if (!ok) {
    error = localError;
    if (localError.code == CalcError::Domain || localError.code == CalcError::DivisionByZero ||
        localError.code == CalcError::Overflow) {
      status = SampleStatus::Undefined;
    } else {
      status = SampleStatus::Fatal;
    }
    return false;
  }
  status = SampleStatus::Ok;
  return true;
}

void addRoot(double* roots, int& count, const double candidate) {
  if (count >= kMaxSolveRoots) return;
  for (int i = 0; i < count; ++i) {
    if (std::fabs(roots[i] - candidate) <= kRootTolerance) return;
  }
  roots[count++] = candidate;
}

void sortRoots(double* roots, const int count) {
  for (int i = 1; i < count; ++i) {
    const double value = roots[i];
    int j = i - 1;
    while (j >= 0 && roots[j] > value) {
      roots[j + 1] = roots[j];
      --j;
    }
    roots[j + 1] = value;
  }
}

void collectVariables(const Ast& ast, const uint8_t nodeIndex, uint32_t* symbols, int& count, bool& overflow) {
  if (nodeIndex >= ast.count || overflow) return;
  const Node& node = ast.nodes[nodeIndex];
  switch (node.kind) {
    case NodeKind::Number:
    case NodeKind::Constant:
      return;
    case NodeKind::Variable: {
      for (int i = 0; i < count; ++i) {
        if (symbols[i] == node.symbol) return;
      }
      if (count >= kMaxLinearUnknowns) {
        overflow = true;
        return;
      }
      symbols[count++] = node.symbol;
      return;
    }
    case NodeKind::Unary:
      collectVariables(ast, node.a, symbols, count, overflow);
      return;
    case NodeKind::Binary:
    case NodeKind::Relation:
      collectVariables(ast, node.a, symbols, count, overflow);
      collectVariables(ast, node.b, symbols, count, overflow);
      return;
    case NodeKind::Call:
      for (uint8_t arg = node.a; arg != kNoNode; arg = ast.nodes[arg].next) {
        collectVariables(ast, arg, symbols, count, overflow);
      }
      return;
  }
}

void restoreSystemVariables(EvalContext& context, const int* slots, const double* saved, const bool* added,
                            const int count) {
  for (int i = count - 1; i >= 0; --i) {
    if (added[i]) {
      --context.variableCount;
    } else {
      context.variables[slots[i]].value = saved[i];
    }
  }
}

bool evaluateSystemEquation(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, const uint32_t* symbols,
                            const double* values, const int symbolCount, double& out, ErrorInfo& error) {
  error = ErrorInfo{};
  int slots[kMaxLinearUnknowns] = {};
  double saved[kMaxLinearUnknowns] = {};
  bool added[kMaxLinearUnknowns] = {};
  int prepared = 0;
  for (int i = 0; i < symbolCount; ++i) {
    int slot = -1;
    for (int j = 0; j < context.variableCount; ++j) {
      if (context.variables[j].symbol == symbols[i]) {
        slot = j;
        break;
      }
    }
    if (slot < 0) {
      if (context.variableCount >= kMaxVariables) {
        error = ErrorInfo{CalcError::TooManyVariables, -1};
        restoreSystemVariables(context, slots, saved, added, prepared);
        return false;
      }
      slot = context.variableCount++;
      context.variables[slot].symbol = symbols[i];
      context.variables[slot].value = 0.0;
      added[i] = true;
    } else {
      saved[i] = context.variables[slot].value;
      added[i] = false;
    }
    slots[i] = slot;
    context.variables[slot].value = values[i];
    ++prepared;
  }

  ErrorInfo localError;
  bool ok = false;
  const Node& node = ast.nodes[nodeIndex];
  if (node.kind != NodeKind::Relation || node.op != static_cast<uint8_t>(RelationOp::Equal)) {
    localError = ErrorInfo{CalcError::InvalidSystem, node.position};
  } else {
    double lhs = 0.0;
    double rhs = 0.0;
    if (evaluateNode(ast, node.a, context, lhs, localError) && evaluateNode(ast, node.b, context, rhs, localError)) {
      out = lhs - rhs;
      ok = true;
    }
  }
  restoreSystemVariables(context, slots, saved, added, prepared);
  if (!ok) {
    error = localError;
    return false;
  }
  return true;
}

bool solveLinearSystem(const Ast& ast, const uint8_t* args, const int equationCount, EvalContext& context,
                       EngineResult& result) {
  if (equationCount < 2 || equationCount > kMaxLinearUnknowns) {
    result.error = ErrorInfo{CalcError::InvalidSystem, ast.nodes[args[0]].position};
    return false;
  }
  uint32_t symbols[kMaxLinearUnknowns] = {};
  int symbolCount = 0;
  bool overflow = false;
  for (int i = 0; i < equationCount; ++i) {
    const Node& node = ast.nodes[args[i]];
    if (node.kind != NodeKind::Relation || node.op != static_cast<uint8_t>(RelationOp::Equal)) {
      result.error = ErrorInfo{CalcError::InvalidSystem, node.position};
      return false;
    }
    collectVariables(ast, node.a, symbols, symbolCount, overflow);
    collectVariables(ast, node.b, symbols, symbolCount, overflow);
  }
  if (overflow || symbolCount != equationCount) {
    result.error = ErrorInfo{CalcError::InvalidSystem, ast.nodes[args[0]].position};
    return false;
  }
  for (int i = 1; i < symbolCount; ++i) {
    const uint32_t value = symbols[i];
    int j = i - 1;
    while (j >= 0 && symbols[j] > value) {
      symbols[j + 1] = symbols[j];
      --j;
    }
    symbols[j + 1] = value;
  }

  double values[kMaxLinearUnknowns] = {};
  for (int row = 0; row < equationCount; ++row) {
    for (int j = 0; j < symbolCount; ++j) values[j] = 0.0;
    double constant = 0.0;
    ErrorInfo error;
    if (!evaluateSystemEquation(ast, args[row], context, symbols, values, symbolCount, constant, error)) {
      result.error = error;
      return false;
    }
    for (int col = 0; col < symbolCount; ++col) {
      for (int j = 0; j < symbolCount; ++j) values[j] = 0.0;
      values[col] = 1.0;
      double atUnit = 0.0;
      if (!evaluateSystemEquation(ast, args[row], context, symbols, values, symbolCount, atUnit, error)) {
        result.error = error;
        return false;
      }
      result.linearWork[row][col] = atUnit - constant;
    }
    result.linearWork[row][symbolCount] = -constant;

    for (int pass = 0; pass < 2; ++pass) {
      for (int j = 0; j < symbolCount; ++j) {
        values[j] = pass == 0 ? 1.0 + 0.25 * j : ((j % 2 == 0 ? 1.0 : -1.0) * (1.25 + 0.1 * j));
      }
      double actual = 0.0;
      if (!evaluateSystemEquation(ast, args[row], context, symbols, values, symbolCount, actual, error)) {
        result.error = error;
        return false;
      }
      double predicted = constant;
      double scale = 1.0 + std::fabs(constant);
      for (int j = 0; j < symbolCount; ++j) {
        const double term = result.linearWork[row][j] * values[j];
        predicted += term;
        scale += std::fabs(term);
      }
      if (!std::isfinite(actual) || !std::isfinite(predicted) || std::fabs(actual - predicted) > 1e-6 * scale) {
        result.error = ErrorInfo{CalcError::NotLinear, ast.nodes[args[row]].position};
        return false;
      }
    }
  }

  double maxCoefficient = 0.0;
  for (int row = 0; row < equationCount; ++row) {
    for (int col = 0; col < symbolCount; ++col) {
      const double magnitude = std::fabs(result.linearWork[row][col]);
      if (magnitude > maxCoefficient) maxCoefficient = magnitude;
    }
  }
  if (maxCoefficient == 0.0) {
    result.error = ErrorInfo{CalcError::SingularSystem, ast.nodes[args[0]].position};
    return false;
  }

  for (int col = 0; col < symbolCount; ++col) {
    int pivot = col;
    double best = std::fabs(result.linearWork[col][col]);
    for (int row = col + 1; row < equationCount; ++row) {
      const double magnitude = std::fabs(result.linearWork[row][col]);
      if (magnitude > best) {
        best = magnitude;
        pivot = row;
      }
    }
    if (best <= 1e-12 * maxCoefficient) {
      result.error = ErrorInfo{CalcError::SingularSystem, ast.nodes[args[0]].position};
      return false;
    }
    if (pivot != col) {
      for (int k = col; k <= symbolCount; ++k) {
        const double temp = result.linearWork[col][k];
        result.linearWork[col][k] = result.linearWork[pivot][k];
        result.linearWork[pivot][k] = temp;
      }
    }
    for (int row = col + 1; row < equationCount; ++row) {
      const double factor = result.linearWork[row][col] / result.linearWork[col][col];
      if (factor == 0.0) continue;
      for (int k = col; k <= symbolCount; ++k) {
        result.linearWork[row][k] -= factor * result.linearWork[col][k];
      }
      result.linearWork[row][col] = 0.0;
    }
  }

  double solution[kMaxLinearUnknowns] = {};
  for (int row = symbolCount - 1; row >= 0; --row) {
    double sum = result.linearWork[row][symbolCount];
    for (int col = row + 1; col < symbolCount; ++col) {
      sum -= result.linearWork[row][col] * solution[col];
    }
    const double pivot = result.linearWork[row][row];
    if (std::fabs(pivot) <= 1e-14 || !std::isfinite(pivot)) {
      result.error = ErrorInfo{CalcError::SingularSystem, ast.nodes[args[0]].position};
      return false;
    }
    solution[row] = sum / pivot;
    if (!std::isfinite(solution[row])) {
      result.error = ErrorInfo{CalcError::Overflow, ast.nodes[args[0]].position};
      return false;
    }
  }

  result.rootCount = symbolCount;
  result.rootVariableCount = symbolCount;
  for (int i = 0; i < symbolCount; ++i) {
    result.rootVariables[i] = symbols[i];
    result.roots[i] = solution[i];
  }
  result.solveLo = 0.0;
  result.solveHi = 0.0;
  result.ok = true;
  return true;
}

bool bisect(const Ast& ast, const uint8_t exprNode, EvalContext& context, const uint32_t symbol, double a, double b,
            double fa, double fb, double& root, ErrorInfo& error) {
  if (fa == 0.0) {
    root = a;
    return true;
  }
  if (fb == 0.0) {
    root = b;
    return true;
  }
  for (int i = 0; i < 60; ++i) {
    const double mid = (a + b) * 0.5;
    double fm = 0.0;
    SampleStatus status = SampleStatus::Ok;
    if (!evaluateAt(ast, exprNode, context, symbol, mid, fm, error, status)) {
      if (status == SampleStatus::Undefined) return false;
      return false;
    }
    if (std::fabs(fm) <= kZeroTolerance) {
      root = mid;
      return true;
    }
    if ((b - a) <= 1e-12 * (1.0 + std::fabs(a) + std::fabs(b))) {
      root = mid;
      return true;
    }
    if ((fa < 0.0 && fm > 0.0) || (fa > 0.0 && fm < 0.0)) {
      b = mid;
      fb = fm;
    } else {
      a = mid;
      fa = fm;
    }
  }
  root = (a + b) * 0.5;
  return true;
}

}  // namespace

bool solveStatement(const Ast& ast, const uint8_t solveCallNode, EvalContext& context, EngineResult& result) {
  if (solveCallNode >= ast.count) {
    result.error = ErrorInfo{CalcError::Syntax, -1};
    return false;
  }
  uint8_t args[8] = {};
  int argc = 0;
  for (uint8_t arg = ast.nodes[solveCallNode].a; arg != kNoNode; arg = ast.nodes[arg].next) {
    if (argc >= 8) {
      result.error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[solveCallNode].position};
      return false;
    }
    args[argc++] = arg;
  }
  if (argc >= 2) {
    bool allRelations = true;
    for (int i = 0; i < argc; ++i) {
      if (ast.nodes[args[i]].kind != NodeKind::Relation) {
        allRelations = false;
        break;
      }
    }
    if (allRelations) return solveLinearSystem(ast, args, argc, context, result);
  }
  if (argc == 3 || argc < 1 || argc > 4) {
    result.error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[solveCallNode].position};
    return false;
  }

  const uint8_t exprNode = args[0];
  uint32_t variableSymbol = static_cast<uint32_t>('x');
  if (argc >= 2) {
    const Node& varNode = ast.nodes[args[1]];
    if (varNode.kind != NodeKind::Variable) {
      result.error = ErrorInfo{CalcError::InvalidVariable, varNode.position};
      return false;
    }
    variableSymbol = varNode.symbol;
  }

  double lo = kDefaultLo;
  double hi = kDefaultHi;
  if (argc == 4) {
    ErrorInfo error;
    if (!evaluateNode(ast, args[2], context, lo, error) || !evaluateNode(ast, args[3], context, hi, error)) {
      result.error = error;
      return false;
    }
    if (!std::isfinite(lo) || !std::isfinite(hi) || lo >= hi) {
      result.error = ErrorInfo{CalcError::Domain, ast.nodes[args[2]].position};
      return false;
    }
  }

  result.solveLo = lo;
  result.solveHi = hi;
  result.rootVariables[0] = variableSymbol;
  result.rootVariableCount = 1;
  result.rootCount = 0;

  double prevX = 0.0;
  double prevY = 0.0;
  bool prevValid = false;
  bool anyDefined = false;
  ErrorInfo lastError;
  bool fatal = false;

  for (int i = 0; i <= kSampleCount; ++i) {
    const double x = lo + (hi - lo) * static_cast<double>(i) / static_cast<double>(kSampleCount);
    double y = 0.0;
    ErrorInfo error;
    SampleStatus status = SampleStatus::Ok;
    if (!evaluateAt(ast, exprNode, context, variableSymbol, x, y, error, status)) {
      if (status == SampleStatus::Fatal) {
        fatal = true;
        lastError = error;
        break;
      }
      prevValid = false;
      lastError = error;
      continue;
    }
    anyDefined = true;
    if (std::fabs(y) <= kZeroTolerance) {
      addRoot(result.roots, result.rootCount, x);
    }
    if (prevValid && ((prevY < 0.0 && y > 0.0) || (prevY > 0.0 && y < 0.0))) {
      double root = 0.0;
      ErrorInfo bracketError;
      if (bisect(ast, exprNode, context, variableSymbol, prevX, x, prevY, y, root, bracketError)) {
        if (std::isfinite(root)) addRoot(result.roots, result.rootCount, root);
      }
    }
    prevValid = true;
    prevX = x;
    prevY = y;
  }

  if (fatal) {
    result.error = lastError;
    return false;
  }
  if (!anyDefined) {
    result.error = lastError.code != CalcError::None ? lastError : ErrorInfo{CalcError::Domain, -1};
    return false;
  }
  sortRoots(result.roots, result.rootCount);
  result.ok = true;
  return true;
}

}  // namespace calc
