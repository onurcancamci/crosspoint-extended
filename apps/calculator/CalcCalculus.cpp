#include "CalcCalculus.h"

#include <cmath>
#include <cstring>

#include "CalcCas.h"
#include "CalcEval.h"
#include "CalcRational.h"

namespace calc {
namespace {

constexpr int kMaxSumIterations = 100000;

struct Binding {
  int index = -1;
  bool existed = false;
  Value previous;
};

bool bindVariable(EvalContext& context, const Ast& ast, const uint8_t variableNode, const double x, Binding& binding,
                  ErrorInfo& error) {
  if (variableNode >= ast.count) {
    error = ErrorInfo{CalcError::Syntax, -1};
    return false;
  }
  const Node& node = ast.nodes[variableNode];
  if (node.kind != NodeKind::Variable) {
    error = ErrorInfo{CalcError::InvalidVariable, node.position};
    return false;
  }
  const char* name = astName(ast, node.nameOffset, node.nameLength);
  Variable* existing = context.findVariable(name, node.nameLength, node.symbol);
  if (existing != nullptr) {
    binding.index = static_cast<int>(existing - context.variables);
    binding.existed = true;
    binding.previous = existing->value;
    existing->value = Value::real(x);
    return true;
  }
  if (context.variableCount >= kMaxVariables) {
    error = ErrorInfo{CalcError::TooManyVariables, node.position};
    return false;
  }
  binding.index = context.variableCount;
  binding.existed = false;
  Variable& variable = context.variables[context.variableCount++];
  variable = Variable{};
  variable.symbol = node.symbol;
  if (name != nullptr && node.nameLength > 0) {
    const size_t length = node.nameLength < kMaxNameLength ? node.nameLength : kMaxNameLength;
    std::memcpy(variable.name, name, length);
    variable.name[length] = '\0';
  }
  variable.value = Value::real(x);
  return true;
}

void restoreBinding(EvalContext& context, const Binding& binding) {
  if (binding.existed) {
    context.variables[binding.index].value = binding.previous;
  } else if (binding.index == context.variableCount - 1) {
    --context.variableCount;
  }
}

bool evaluateAtPoint(const Ast& ast, const uint8_t exprNode, EvalContext& context, const uint8_t variableNode,
                     const double x, double& value, ErrorInfo& error) {
  Binding binding;
  if (!bindVariable(context, ast, variableNode, x, binding, error)) return false;
  ErrorInfo localError;
  const bool ok = evaluateNode(ast, exprNode, context, value, localError);
  restoreBinding(context, binding);
  if (!ok) {
    error = localError;
    return false;
  }
  if (!std::isfinite(value)) {
    error = ErrorInfo{CalcError::Domain, ast.nodes[exprNode].position};
    return false;
  }
  return true;
}

bool evaluateArgument(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, double& value, ErrorInfo& error) {
  return evaluateNode(ast, nodeIndex, context, value, error);
}

bool derivativeAt(const Ast& ast, const uint8_t exprNode, EvalContext& context, const uint8_t varNode,
                  const double point, double& out, ErrorInfo& error) {
  const double scale = 1.0 + std::fabs(point);
  double results[3] = {};
  bool ok = true;
  for (int level = 0; level < 3; ++level) {
    const double h = 1e-4 * scale / static_cast<double>(1 << level);
    double plus = 0.0;
    double minus = 0.0;
    if (!evaluateAtPoint(ast, exprNode, context, varNode, point + h, plus, error) ||
        !evaluateAtPoint(ast, exprNode, context, varNode, point - h, minus, error)) {
      ok = false;
      break;
    }
    results[level] = (plus - minus) / (2.0 * h);
  }
  if (!ok) return false;
  // Richardson extrapolation for fourth-order central differences.
  const double d1 = (4.0 * results[1] - results[0]) / 3.0;
  const double d2 = (4.0 * results[2] - results[1]) / 3.0;
  out = (16.0 * d2 - d1) / 15.0;
  if (!std::isfinite(out)) {
    error = ErrorInfo{CalcError::Overflow, ast.nodes[exprNode].position};
    return false;
  }
  return true;
}

double simpson(const Ast& ast, const uint8_t exprNode, EvalContext& context, const uint8_t varNode, const double a,
               const double b, const double fa, const double fm, const double fb, const double tolerance,
               const int depth, bool& ok, double& spent, ErrorInfo& error) {
  const double mid = 0.5 * (a + b);
  const double leftMid = 0.5 * (a + mid);
  const double rightMid = 0.5 * (mid + b);
  double flm = 0.0;
  double frm = 0.0;
  if (!evaluateAtPoint(ast, exprNode, context, varNode, leftMid, flm, error) ||
      !evaluateAtPoint(ast, exprNode, context, varNode, rightMid, frm, error)) {
    ok = false;
    return 0.0;
  }
  spent += 2.0;
  const double whole = (b - a) * (fa + 4.0 * fm + fb) / 6.0;
  const double left = (mid - a) * (fa + 4.0 * flm + fm) / 6.0;
  const double right = (b - mid) * (fm + 4.0 * frm + fb) / 6.0;
  const double delta = left + right - whole;
  if (depth <= 0 || std::fabs(delta) <= 15.0 * tolerance) {
    return left + right + delta / 15.0;
  }
  const double leftValue =
      simpson(ast, exprNode, context, varNode, a, mid, fa, flm, fm, tolerance * 0.5, depth - 1, ok, spent, error);
  if (!ok) return 0.0;
  const double rightValue =
      simpson(ast, exprNode, context, varNode, mid, b, fm, frm, fb, tolerance * 0.5, depth - 1, ok, spent, error);
  return leftValue + rightValue;
}

bool evaluateSequence(const Ast& ast, const uint8_t exprNode, EvalContext& context, const uint8_t varNode, double a,
                      double b, bool product, double& out, ErrorInfo& error) {
  bool ok = false;
  const int64_t start = integerFromValue(Value::real(a), ok);
  if (!ok) {
    error = ErrorInfo{CalcError::Domain, ast.nodes[exprNode].position};
    return false;
  }
  const int64_t end = integerFromValue(Value::real(b), ok);
  if (!ok) {
    error = ErrorInfo{CalcError::Domain, ast.nodes[exprNode].position};
    return false;
  }
  if (end < start) {
    error = ErrorInfo{CalcError::Domain, ast.nodes[exprNode].position};
    return false;
  }
  const int64_t count = end - start;
  if (count > kMaxSumIterations) {
    error = ErrorInfo{CalcError::TooComplex, ast.nodes[exprNode].position};
    return false;
  }
  double accumulator = product ? 1.0 : 0.0;
  for (int64_t i = start; i <= end; ++i) {
    double value = 0.0;
    if (!evaluateAtPoint(ast, exprNode, context, varNode, static_cast<double>(i), value, error)) return false;
    if (product) {
      accumulator *= value;
    } else {
      accumulator += value;
    }
    if (!std::isfinite(accumulator)) {
      error = ErrorInfo{CalcError::Overflow, ast.nodes[exprNode].position};
      return false;
    }
    if (i == end) break;
  }
  out = accumulator;
  return true;
}

bool astContainsTrig(const Ast& ast, const uint8_t nodeIndex, const int depth = 0) {
  if (nodeIndex >= ast.count || depth > 64) return false;
  const Node& node = ast.nodes[nodeIndex];
  if (node.kind == NodeKind::Call) {
    const FunctionId id = static_cast<FunctionId>(node.op);
    switch (id) {
      case FunctionId::Sin:
      case FunctionId::Cos:
      case FunctionId::Tan:
      case FunctionId::Sec:
      case FunctionId::Csc:
      case FunctionId::Cot:
      case FunctionId::Asin:
      case FunctionId::Acos:
      case FunctionId::Atan:
      case FunctionId::Atan2:
        return true;
      default:
        break;
    }
  }
  if (node.kind == NodeKind::Unary) return astContainsTrig(ast, node.a, depth + 1);
  if (node.kind == NodeKind::Binary || node.kind == NodeKind::Relation || node.kind == NodeKind::Convert) {
    return astContainsTrig(ast, node.a, depth + 1) || astContainsTrig(ast, node.b, depth + 1);
  }
  if (node.kind == NodeKind::Call) {
    for (uint8_t arg = node.a; arg != kNoNode; arg = ast.nodes[arg].next) {
      if (astContainsTrig(ast, arg, depth + 1)) return true;
    }
  }
  return false;
}

bool evaluateLimitAt(const Ast& ast, const uint8_t exprNode, EvalContext& context, const uint8_t varNode,
                     const double point, const double delta, double& out, ErrorInfo& error) {
  double value = 0.0;
  if (!evaluateAtPoint(ast, exprNode, context, varNode, point + delta, value, error)) return false;
  out = value;
  return true;
}

}  // namespace

bool evaluateCalculusBuiltin(const FunctionId id, const Ast& ast, const uint8_t firstArg, const int argc,
                             EvalContext& context, Value& out, ErrorInfo& error) {
  error = ErrorInfo{};
  if (firstArg == kNoNode) {
    error = ErrorInfo{CalcError::ArgumentCount, 0};
    return false;
  }
  const uint8_t exprNode = firstArg;
  const uint8_t secondArg = ast.nodes[exprNode].next;
  if (secondArg == kNoNode) {
    error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[exprNode].position};
    return false;
  }
  const uint8_t varNode = secondArg;
  const uint8_t thirdArg = ast.nodes[varNode].next;
  const uint8_t fourthArg = thirdArg != kNoNode ? ast.nodes[thirdArg].next : kNoNode;

  if (id == FunctionId::Deriv || id == FunctionId::NDeriv) {
    if (argc != 3 || thirdArg == kNoNode) {
      error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[exprNode].position};
      return false;
    }
    double point = 0.0;
    if (!evaluateArgument(ast, thirdArg, context, point, error)) return false;
    double result = 0.0;
    if (!derivativeAt(ast, exprNode, context, varNode, point, result, error)) return false;
    out = Value::real(result);
    return true;
  }
  if (id == FunctionId::Integral) {
    if (argc != 4 || fourthArg == kNoNode) {
      error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[exprNode].position};
      return false;
    }
    double a = 0.0;
    double b = 0.0;
    if (!evaluateArgument(ast, thirdArg, context, a, error) || !evaluateArgument(ast, fourthArg, context, b, error)) {
      return false;
    }
    if (!std::isfinite(a) || !std::isfinite(b) || a == b) {
      out = Value::real(0.0);
      return true;
    }
    double total = 1.0;
    if (a > b) {
      const double temp = a;
      a = b;
      b = temp;
      total = -1.0;
    }
    double fa = 0.0;
    double fm = 0.0;
    double fb = 0.0;
    if (!evaluateAtPoint(ast, exprNode, context, varNode, a, fa, error) ||
        !evaluateAtPoint(ast, exprNode, context, varNode, 0.5 * (a + b), fm, error) ||
        !evaluateAtPoint(ast, exprNode, context, varNode, b, fb, error)) {
      return false;
    }
    bool ok = true;
    double spent = 3.0;
    const double tolerance = 1e-9 * (1.0 + std::fabs(b - a));
    const double integral = simpson(ast, exprNode, context, varNode, a, b, fa, fm, fb, tolerance, 12, ok, spent, error);
    if (!ok) return false;
    out = Value::real(total * integral);
    return true;
  }
  if (id == FunctionId::Sum || id == FunctionId::Prod) {
    if (argc != 4 || fourthArg == kNoNode) {
      error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[exprNode].position};
      return false;
    }
    double a = 0.0;
    double b = 0.0;
    if (!evaluateArgument(ast, thirdArg, context, a, error) || !evaluateArgument(ast, fourthArg, context, b, error)) {
      return false;
    }
    double result = 0.0;
    if (!evaluateSequence(ast, exprNode, context, varNode, a, b, id == FunctionId::Prod, result, error)) {
      return false;
    }
    out = Value::real(result);
    return true;
  }
  if (id == FunctionId::Limit) {
    if (argc < 3 || argc > 4 || thirdArg == kNoNode) {
      error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[exprNode].position};
      return false;
    }
    double point = 0.0;
    if (!evaluateArgument(ast, thirdArg, context, point, error)) return false;
    int side = 0;
    if (fourthArg != kNoNode) {
      double sideValue = 0.0;
      if (!evaluateArgument(ast, fourthArg, context, sideValue, error)) return false;
      if (sideValue > 0.0) side = 1;
      if (sideValue < 0.0) side = -1;
    }
    if (side == 0 && (context.angleMode == AngleMode::Radians || !astContainsTrig(ast, exprNode))) {
      RationalNumber pointRational;
      if (rationalFromDouble(point, pointRational) && pointRational.denominator <= 10000) {
        char variableName[kMaxNameLength + 1] = "x";
        if (varNode < ast.count) {
          const Node& variableNode = ast.nodes[varNode];
          if (variableNode.nameLength > 0) {
            const char* name = astName(ast, variableNode.nameOffset, variableNode.nameLength);
            const int length = variableNode.nameLength < kMaxNameLength ? variableNode.nameLength : kMaxNameLength;
            std::memcpy(variableName, name, static_cast<size_t>(length));
            variableName[length] = '\0';
          }
        }
        CasWorkspace& cas = context.workspace.cas;
        const uint16_t root = casFromAst(ast, exprNode, cas);
        if (root != kCasInvalid) {
          bool resolved = false;
          bool exists = false;
          RationalNumber limitValue;
          if (casLimitAt(cas, root, variableName, pointRational, resolved, exists, limitValue)) {
            if (!exists) {
              error = ErrorInfo{CalcError::LimitDoesNotExist, ast.nodes[exprNode].position};
              return false;
            }
            out = Value::rational(limitValue);
            return true;
          }
        }
      }
    }
    if (side == 0) {
      double leftValue = 0.0;
      double rightValue = 0.0;
      bool leftOk = false;
      bool rightOk = false;
      for (int attempt = 0; attempt < 4; ++attempt) {
        const double delta = std::pow(10.0, -2.0 - attempt);
        ErrorInfo leftError;
        ErrorInfo rightError;
        leftOk = evaluateLimitAt(ast, exprNode, context, varNode, point, -delta, leftValue, leftError);
        rightOk = evaluateLimitAt(ast, exprNode, context, varNode, point, delta, rightValue, rightError);
        if (!leftOk && !rightOk) {
          error = leftError.code != CalcError::None ? leftError : rightError;
          return false;
        }
        if (leftOk && rightOk && std::fabs(leftValue - rightValue) <= 1e-4 * (1.0 + std::fabs(leftValue))) break;
      }
      if (!leftOk && !rightOk) {
        error = ErrorInfo{CalcError::LimitDoesNotExist, ast.nodes[exprNode].position};
        return false;
      }
      if (leftOk && rightOk) {
        const double tolerance = 1e-3 * (1.0 + std::fabs(leftValue) + std::fabs(rightValue));
        if (std::fabs(leftValue - rightValue) > tolerance && std::isfinite(leftValue) && std::isfinite(rightValue)) {
          error = ErrorInfo{CalcError::LimitDoesNotExist, ast.nodes[exprNode].position};
          return false;
        }
        out = Value::real(0.5 * (leftValue + rightValue));
        return true;
      }
      out = Value::real(leftOk ? leftValue : rightValue);
      return true;
    }
    double value = 0.0;
    ErrorInfo lastError;
    for (int attempt = 0; attempt < 5; ++attempt) {
      const double delta = side * std::pow(10.0, -2.0 - attempt);
      if (evaluateLimitAt(ast, exprNode, context, varNode, point, delta, value, lastError)) {
        if (std::isfinite(value)) {
          out = Value::real(value);
          return true;
        }
      }
    }
    error = ErrorInfo{CalcError::LimitDoesNotExist, ast.nodes[exprNode].position};
    return false;
  }
  error = ErrorInfo{CalcError::Unsupported, ast.nodes[exprNode].position};
  return false;
}

}  // namespace calc
