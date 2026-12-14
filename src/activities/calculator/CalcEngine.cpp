#include "CalcEngine.h"

#include <cmath>
#include <limits>

#include "CalcSolver.h"

namespace calc {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kE = 2.71828182845904523536;

bool isIntegerValue(const double value) { return std::isfinite(value) && std::floor(value) == value; }

bool checkBinaryResult(const double value, const double left, const double right, double& out, CalcError& error) {
  if (std::isnan(value)) {
    error = CalcError::Domain;
    return false;
  }
  if (std::isinf(value) && !std::isinf(left) && !std::isinf(right)) {
    error = CalcError::Overflow;
    return false;
  }
  out = value;
  error = CalcError::None;
  return true;
}

bool applyBinary(const BinaryOp op, const double left, const double right, double& out, CalcError& error) {
  switch (op) {
    case BinaryOp::Add:
      return checkBinaryResult(left + right, left, right, out, error);
    case BinaryOp::Subtract:
      return checkBinaryResult(left - right, left, right, out, error);
    case BinaryOp::Multiply:
      return checkBinaryResult(left * right, left, right, out, error);
    case BinaryOp::Divide:
      if (right == 0.0) {
        error = CalcError::DivisionByZero;
        return false;
      }
      return checkBinaryResult(left / right, left, right, out, error);
    case BinaryOp::Power:
      if (left == 0.0 && right < 0.0) {
        error = CalcError::DivisionByZero;
        return false;
      }
      if (left < 0.0 && !isIntegerValue(right)) {
        error = CalcError::Domain;
        return false;
      }
      return checkBinaryResult(std::pow(left, right), left, right, out, error);
  }
  error = CalcError::Syntax;
  return false;
}

}  // namespace

bool EvalContext::getVariable(const uint32_t symbol, double& out) const {
  for (int i = 0; i < variableCount; ++i) {
    if (variables[i].symbol == symbol) {
      out = variables[i].value;
      return true;
    }
  }
  return false;
}

bool EvalContext::setVariable(const uint32_t symbol, const double value) {
  for (int i = 0; i < variableCount; ++i) {
    if (variables[i].symbol == symbol) {
      variables[i].value = value;
      return true;
    }
  }
  if (variableCount >= kMaxVariables) return false;
  variables[variableCount].symbol = symbol;
  variables[variableCount].value = value;
  ++variableCount;
  return true;
}

bool evaluateNode(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, double& value, ErrorInfo& error) {
  if (nodeIndex >= ast.count) {
    error = ErrorInfo{CalcError::Syntax, -1};
    return false;
  }
  const Node& node = ast.nodes[nodeIndex];
  switch (node.kind) {
    case NodeKind::Number:
      value = node.number;
      return true;
    case NodeKind::Variable:
      if (!context.getVariable(node.symbol, value)) {
        error = ErrorInfo{CalcError::UndefinedVariable, node.position};
        return false;
      }
      return true;
    case NodeKind::Constant:
      switch (static_cast<ConstantId>(node.op)) {
        case ConstantId::Pi:
          value = kPi;
          return true;
        case ConstantId::E:
          value = kE;
          return true;
        case ConstantId::Tau:
          value = 2.0 * kPi;
          return true;
        case ConstantId::Inf:
          value = std::numeric_limits<double>::infinity();
          return true;
        case ConstantId::Ans:
          value = context.ans;
          return true;
        case ConstantId::Count:
          break;
      }
      error = ErrorInfo{CalcError::Syntax, node.position};
      return false;
    case NodeKind::Unary: {
      double child = 0.0;
      if (!evaluateNode(ast, node.a, context, child, error)) return false;
      CalcError code = CalcError::None;
      switch (static_cast<UnaryOp>(node.op)) {
        case UnaryOp::Negate:
          value = -child;
          return true;
        case UnaryOp::Factorial:
          if (!applyFactorial(child, value, code)) {
            error = ErrorInfo{code, node.position};
            return false;
          }
          return true;
        case UnaryOp::Percent:
          if (!applyPercent(child, value, code)) {
            error = ErrorInfo{code, node.position};
            return false;
          }
          return true;
      }
      error = ErrorInfo{CalcError::Syntax, node.position};
      return false;
    }
    case NodeKind::Binary: {
      double left = 0.0;
      double right = 0.0;
      if (!evaluateNode(ast, node.a, context, left, error)) return false;
      if (!evaluateNode(ast, node.b, context, right, error)) return false;
      CalcError code = CalcError::None;
      if (!applyBinary(static_cast<BinaryOp>(node.op), left, right, value, code)) {
        error = ErrorInfo{code, node.position};
        return false;
      }
      return true;
    }
    case NodeKind::Call: {
      const FunctionId id = static_cast<FunctionId>(node.op);
      if (id == FunctionId::Solve) {
        // solve(...) is only valid as a top-level statement; the solver runs
        // after parsing and reports its own errors.
        error = ErrorInfo{CalcError::Unsupported, node.position};
        return false;
      }
      const FunctionInfo* info = functionInfo(id);
      if (info == nullptr) {
        error = ErrorInfo{CalcError::UnknownFunction, node.position};
        return false;
      }
      double args[8] = {};
      int argc = 0;
      uint8_t arg = node.a;
      while (arg != kNoNode) {
        if (argc >= 8 || arg >= ast.count) {
          error = ErrorInfo{CalcError::ArgumentCount, node.position};
          return false;
        }
        if (!evaluateNode(ast, arg, context, args[argc], error)) return false;
        ++argc;
        arg = ast.nodes[arg].next;
      }
      CalcError code = CalcError::None;
      if (!callBuiltin(id, args, argc, context.angleMode, context.rngState, value, code)) {
        error = ErrorInfo{code, node.position};
        return false;
      }
      return true;
    }
    case NodeKind::Relation:
      error = ErrorInfo{CalcError::RelationNotAllowed, node.position};
      return false;
  }
  error = ErrorInfo{CalcError::Syntax, node.position};
  return false;
}

bool evaluateStatement(const char* text, const int length, EvalContext& context, Ast& ast, EngineResult& result) {
  result = EngineResult{};
  ParsedStatement statement;
  if (!parseStatement(text, length, ast, statement)) {
    result.error = statement.error;
    return false;
  }
  result.kind = statement.kind;
  if (statement.kind == StatementKind::Solve) {
    if (!solveStatement(ast, statement.root, context, result)) return false;
    if (result.rootCount > 0) context.ans = result.roots[0];
    return true;
  }
  double value = 0.0;
  ErrorInfo error;
  if (!evaluateNode(ast, statement.root, context, value, error)) {
    result.error = error;
    return false;
  }
  if (statement.kind == StatementKind::Assignment) {
    if (!context.setVariable(statement.assignSymbol, value)) {
      result.error = ErrorInfo{CalcError::TooManyVariables, statement.assignPosition};
      return false;
    }
    result.assignSymbol = statement.assignSymbol;
  }
  context.ans = value;
  result.value = value;
  result.ok = true;
  return true;
}

}  // namespace calc
