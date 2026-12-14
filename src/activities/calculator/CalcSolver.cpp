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
  uint8_t args[4] = {};
  int argc = 0;
  for (uint8_t arg = ast.nodes[solveCallNode].a; arg != kNoNode; arg = ast.nodes[arg].next) {
    if (argc >= 4) {
      result.error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[solveCallNode].position};
      return false;
    }
    args[argc++] = arg;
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
