#include "CalcEval.h"

#include <cmath>
#include <cstring>
#include <limits>

#include "CalcCalculus.h"
#include "CalcCas.h"
#include "CalcComplex.h"
#include "CalcMatrix.h"
#include "CalcRational.h"
#include "CalcStats.h"
#include "CalcUnit.h"

namespace calc {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kE = 2.71828182845904523536;
constexpr int kMaxEvalDepth = 96;
constexpr int kMaxEvaluateCallArgs = 8;

bool finiteReal(const double value, CalcError& error) {
  if (std::isnan(value)) {
    error = CalcError::Domain;
    return false;
  }
  if (std::isinf(value)) {
    error = CalcError::Overflow;
    return false;
  }
  error = CalcError::None;
  return true;
}

bool isNumberLike(const Value& value) {
  return value.kind == ValueKind::Real || value.kind == ValueKind::Rational || value.kind == ValueKind::Complex ||
         value.kind == ValueKind::Bool;
}

bool valueIsInteger(const Value& value, int64_t& out) {
  if (value.kind == ValueKind::Rational) {
    if (!rationalIsInteger(value.payload.rational)) return false;
    out = value.payload.rational.numerator;
    return true;
  }
  if (value.kind == ValueKind::Real) {
    if (!std::isfinite(value.payload.real) || std::floor(value.payload.real) != value.payload.real) return false;
    if (std::fabs(value.payload.real) > 9007199254740992.0) return false;
    out = static_cast<int64_t>(value.payload.real);
    return true;
  }
  if (value.kind == ValueKind::Bool) {
    out = value.payload.boolean ? 1 : 0;
    return true;
  }
  return false;
}

Value makeRealOrError(const double value, CalcError& error, bool& ok) {
  ok = finiteReal(value, error);
  if (!ok) return Value{};
  return Value::real(value);
}

bool equalsUnitMarker(const UnitQuantity& quantity) {
  if (quantity.denUnit != 0 || quantity.numUnit == 0) return false;
  const UnitDef* def = unitById(quantity.numUnit);
  if (def == nullptr) return false;
  const double marker = unitToSI(1.0, *def);
  return std::fabs(quantity.siValue - marker) <= 1e-12 * (1.0 + std::fabs(marker)) &&
         std::fabs(quantity.displayScale - def->scale) <= 1e-15 * (1.0 + def->scale);
}

bool unitArithmetic(const BinaryOp op, const Value& left, const Value& right, ValueWorkspace& workspace, Value& out,
                    CalcError& error) {
  const bool leftUnit = left.kind == ValueKind::Unit;
  const bool rightUnit = right.kind == ValueKind::Unit;
  const UnitQuantity* leftUnitValue = leftUnit ? workspace.unitAt(left.payload.handle) : nullptr;
  const UnitQuantity* rightUnitValue = rightUnit ? workspace.unitAt(right.payload.handle) : nullptr;
  if (leftUnit && leftUnitValue == nullptr) {
    error = CalcError::Domain;
    return false;
  }
  if (rightUnit && rightUnitValue == nullptr) {
    error = CalcError::Domain;
    return false;
  }
  if (!leftUnit && !rightUnit) return false;

  if (leftUnit && rightUnit) {
    if (op == BinaryOp::Add || op == BinaryOp::Subtract) {
      if (!unitDimsCompatible(leftUnitValue->dims, rightUnitValue->dims)) {
        error = CalcError::UnitMismatch;
        return false;
      }
      UnitQuantity result = *leftUnitValue;
      const double other = rightUnitValue->siValue;
      result.siValue = op == BinaryOp::Add ? leftUnitValue->siValue + other : leftUnitValue->siValue - other;
      out = workspace.makeUnitValue(result);
      if (out.kind == ValueKind::Invalid) {
        error = CalcError::TooComplex;
        return false;
      }
      error = CalcError::None;
      return true;
    }
    if (op == BinaryOp::Multiply) {
      UnitQuantity result = unitMultiply(*leftUnitValue, *rightUnitValue);
      out = workspace.makeUnitValue(result);
      if (out.kind == ValueKind::Invalid) {
        error = CalcError::TooComplex;
        return false;
      }
      error = CalcError::None;
      return true;
    }
    if (op == BinaryOp::Divide) {
      bool divisionByZero = false;
      UnitQuantity result = unitDivide(*leftUnitValue, *rightUnitValue, divisionByZero);
      if (divisionByZero) {
        error = CalcError::DivisionByZero;
        return false;
      }
      out = workspace.makeUnitValue(result);
      if (out.kind == ValueKind::Invalid) {
        error = CalcError::TooComplex;
        return false;
      }
      error = CalcError::None;
      return true;
    }
    error = CalcError::UnitMismatch;
    return false;
  }

  double scalar = 0.0;
  CalcError scalarError = CalcError::None;
  const Value& scalarValue = leftUnit ? right : left;
  if (!scalarToDouble(scalarValue, scalar, scalarError)) {
    error = scalarError;
    return false;
  }
  if (op == BinaryOp::Add || op == BinaryOp::Subtract) {
    error = CalcError::UnitMismatch;
    return false;
  }
  if (leftUnit) {
    const UnitQuantity& quantity = *leftUnitValue;
    if (op == BinaryOp::Multiply) {
      UnitQuantity result = quantity;
      if (quantity.denUnit == 0 && quantity.numUnit != 0) {
        const UnitDef* def = unitById(quantity.numUnit);
        if (def != nullptr && def->offset != 0.0 && equalsUnitMarker(quantity)) {
          result.siValue = unitToSI(scalar, *def);
        } else {
          result.siValue = quantity.siValue * scalar;
        }
      } else {
        result.siValue = quantity.siValue * scalar;
      }
      out = workspace.makeUnitValue(result);
      if (out.kind == ValueKind::Invalid) {
        error = CalcError::TooComplex;
        return false;
      }
      error = CalcError::None;
      return true;
    }
    if (op == BinaryOp::Divide) {
      if (scalar == 0.0) {
        error = CalcError::DivisionByZero;
        return false;
      }
      UnitQuantity result = quantity;
      result.siValue = quantity.siValue / scalar;
      out = workspace.makeUnitValue(result);
      if (out.kind == ValueKind::Invalid) {
        error = CalcError::TooComplex;
        return false;
      }
      error = CalcError::None;
      return true;
    }
    error = CalcError::UnitMismatch;
    return false;
  }
  // scalar op unit
  const UnitQuantity& quantity = *rightUnitValue;
  if (op == BinaryOp::Multiply) {
    UnitQuantity result = quantity;
    if (quantity.denUnit == 0 && quantity.numUnit != 0) {
      const UnitDef* def = unitById(quantity.numUnit);
      if (def != nullptr && def->offset != 0.0 && equalsUnitMarker(quantity)) {
        result.siValue = unitToSI(scalar, *def);
      } else {
        result.siValue = scalar * quantity.siValue;
      }
    } else {
      result.siValue = scalar * quantity.siValue;
    }
    out = workspace.makeUnitValue(result);
    if (out.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    error = CalcError::None;
    return true;
  }
  if (op == BinaryOp::Divide) {
    if (quantity.siValue == 0.0) {
      error = CalcError::DivisionByZero;
      return false;
    }
    UnitQuantity result;
    result.siValue = scalar / quantity.siValue;
    unitCombineDims(UnitQuantity{}.dims, quantity.dims, result.dims, -1);
    result.displayScale = 1.0;
    out = workspace.makeUnitValue(result);
    if (out.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    error = CalcError::None;
    return true;
  }
  error = CalcError::UnitMismatch;
  return false;
}

bool applyScalarBinary(const BinaryOp op, const Value& left, const Value& right, Value& out, CalcError& error) {
  if (op == BinaryOp::LogicalAnd || op == BinaryOp::LogicalOr || op == BinaryOp::LogicalXor) {
    if (left.kind == ValueKind::Bool && right.kind == ValueKind::Bool) {
      const bool a = left.payload.boolean;
      const bool b = right.payload.boolean;
      out = Value::boolean(op == BinaryOp::LogicalAnd ? (a && b) : op == BinaryOp::LogicalOr ? (a || b) : (a != b));
      error = CalcError::None;
      return true;
    }
    int64_t a = 0;
    int64_t b = 0;
    if (!valueIsInteger(left, a) || !valueIsInteger(right, b)) {
      error = CalcError::Domain;
      return false;
    }
    const int64_t result = op == BinaryOp::LogicalAnd ? (a & b) : (op == BinaryOp::LogicalOr ? (a | b) : (a ^ b));
    out = Value::rational(RationalNumber{result, 1});
    error = CalcError::None;
    return true;
  }
  if (op == BinaryOp::ShiftLeft || op == BinaryOp::ShiftRight) {
    int64_t a = 0;
    int64_t b = 0;
    if (!valueIsInteger(left, a) || !valueIsInteger(right, b) || b < 0 || b >= 64) {
      error = CalcError::Domain;
      return false;
    }
    const int64_t result = op == BinaryOp::ShiftLeft ? static_cast<int64_t>(static_cast<uint64_t>(a) << b) : (a >> b);
    out = Value::rational(RationalNumber{result, 1});
    error = CalcError::None;
    return true;
  }
  if (!isNumberLike(left) || !isNumberLike(right)) {
    error = CalcError::Unsupported;
    return false;
  }
  if (left.kind == ValueKind::Complex || right.kind == ValueKind::Complex) {
    ComplexNumber a{};
    ComplexNumber b{};
    if (!valueToComplex(left, a, error) || !valueToComplex(right, b, error)) return false;
    ComplexNumber result{};
    switch (op) {
      case BinaryOp::Add:
        result = complexAdd(a, b);
        break;
      case BinaryOp::Subtract:
        result = complexSub(a, b);
        break;
      case BinaryOp::Multiply:
        result = complexMul(a, b);
        break;
      case BinaryOp::Divide: {
        bool divisionByZero = false;
        result = complexDiv(a, b, divisionByZero);
        if (divisionByZero) {
          error = CalcError::DivisionByZero;
          return false;
        }
        break;
      }
      case BinaryOp::Power:
        if (!complexPow(a, b, result, error)) return false;
        break;
      default:
        error = CalcError::Unsupported;
        return false;
    }
    return makeComplexResult(result, out, error);
  }
  if (left.kind == ValueKind::Rational && right.kind == ValueKind::Rational) {
    const RationalNumber& a = left.payload.rational;
    const RationalNumber& b = right.payload.rational;
    RationalNumber result{0, 1};
    bool exact = false;
    switch (op) {
      case BinaryOp::Add:
        exact = rationalAdd(a, b, result);
        break;
      case BinaryOp::Subtract:
        exact = rationalSub(a, b, result);
        break;
      case BinaryOp::Multiply:
        exact = rationalMul(a, b, result);
        break;
      case BinaryOp::Divide:
        if (b.numerator == 0) {
          error = CalcError::DivisionByZero;
          return false;
        }
        exact = rationalDiv(a, b, result);
        break;
      case BinaryOp::Power: {
        int64_t exponent = 0;
        if (valueIsInteger(right, exponent)) {
          CalcError powError = CalcError::None;
          exact = rationalPow(a, exponent, result, powError);
          if (!exact && powError == CalcError::DivisionByZero) {
            error = powError;
            return false;
          }
        }
        break;
      }
      default:
        break;
    }
    if (exact) {
      out = Value::rational(result);
      error = CalcError::None;
      return true;
    }
    // Exact overflow falls back to double arithmetic below.
  }
  double a = 0.0;
  double b = 0.0;
  if (!scalarToDouble(left, a, error) || !scalarToDouble(right, b, error)) return false;
  double result = 0.0;
  switch (op) {
    case BinaryOp::Add:
      result = a + b;
      break;
    case BinaryOp::Subtract:
      result = a - b;
      break;
    case BinaryOp::Multiply:
      result = a * b;
      break;
    case BinaryOp::Divide:
      if (b == 0.0) {
        error = CalcError::DivisionByZero;
        return false;
      }
      result = a / b;
      break;
    case BinaryOp::Power:
      if (a == 0.0 && b < 0.0) {
        error = CalcError::DivisionByZero;
        return false;
      }
      if (a < 0.0 && std::floor(b) != b) {
        ComplexNumber base{a, 0.0};
        ComplexNumber exponent{b, 0.0};
        ComplexNumber complexResult{};
        if (!complexPow(base, exponent, complexResult, error)) return false;
        return makeComplexResult(complexResult, out, error);
      }
      result = std::pow(a, b);
      break;
    default:
      error = CalcError::Unsupported;
      return false;
  }
  if (!finiteReal(result, error)) return false;
  out = Value::real(result);
  return true;
}

bool complexFunction(const FunctionId id, const ComplexNumber& input, ComplexNumber& out, CalcError& error) {
  switch (id) {
    case FunctionId::Sqrt:
      error = CalcError::None;
      return complexSqrt(input, out);
    case FunctionId::Exp:
      return complexExp(input, out, error);
    case FunctionId::Ln:
      return complexLn(input, out, error);
    case FunctionId::Log10:
      return complexLog10(input, out, error);
    case FunctionId::Log2: {
      ComplexNumber lnValue;
      if (!complexLn(input, lnValue, error)) return false;
      const double inv = 1.0 / std::log(2.0);
      out = ComplexNumber{lnValue.real * inv, lnValue.imag * inv};
      return true;
    }
    case FunctionId::Sin:
      return complexSin(input, out, error);
    case FunctionId::Cos:
      return complexCos(input, out, error);
    case FunctionId::Tan:
      return complexTan(input, out, error);
    case FunctionId::Asin:
      return complexAsin(input, out, error);
    case FunctionId::Acos:
      return complexAcos(input, out, error);
    case FunctionId::Atan:
      return complexAtan(input, out, error);
    case FunctionId::Sinh:
      return complexSinh(input, out, error);
    case FunctionId::Cosh:
      return complexCosh(input, out, error);
    case FunctionId::Tanh:
      return complexTanh(input, out, error);
    case FunctionId::Asinh:
      return complexAsinh(input, out, error);
    case FunctionId::Acosh:
      return complexAcosh(input, out, error);
    case FunctionId::Atanh:
      return complexAtanh(input, out, error);
    case FunctionId::Sec: {
      ComplexNumber c;
      if (!complexCos(input, c, error)) return false;
      bool byZero = false;
      out = complexDiv(ComplexNumber{1.0, 0.0}, c, byZero);
      if (byZero) {
        error = CalcError::Domain;
        return false;
      }
      return true;
    }
    case FunctionId::Csc: {
      ComplexNumber s;
      if (!complexSin(input, s, error)) return false;
      bool byZero = false;
      out = complexDiv(ComplexNumber{1.0, 0.0}, s, byZero);
      if (byZero) {
        error = CalcError::Domain;
        return false;
      }
      return true;
    }
    case FunctionId::Cot: {
      ComplexNumber s;
      ComplexNumber c;
      if (!complexSin(input, s, error) || !complexCos(input, c, error)) return false;
      bool byZero = false;
      out = complexDiv(c, s, byZero);
      if (byZero) {
        error = CalcError::Domain;
        return false;
      }
      return true;
    }
    case FunctionId::Sech: {
      ComplexNumber c;
      if (!complexCosh(input, c, error)) return false;
      bool byZero = false;
      out = complexDiv(ComplexNumber{1.0, 0.0}, c, byZero);
      if (byZero) {
        error = CalcError::Domain;
        return false;
      }
      return true;
    }
    case FunctionId::Csch: {
      ComplexNumber s;
      if (!complexSinh(input, s, error)) return false;
      bool byZero = false;
      out = complexDiv(ComplexNumber{1.0, 0.0}, s, byZero);
      if (byZero) {
        error = CalcError::DivisionByZero;
        return false;
      }
      return true;
    }
    case FunctionId::Coth: {
      ComplexNumber s;
      ComplexNumber c;
      if (!complexSinh(input, s, error) || !complexCosh(input, c, error)) return false;
      bool byZero = false;
      out = complexDiv(c, s, byZero);
      if (byZero) {
        error = CalcError::DivisionByZero;
        return false;
      }
      return true;
    }
    case FunctionId::Asech: {
      if (input.real == 0.0 && input.imag == 0.0) {
        error = CalcError::Domain;
        return false;
      }
      bool byZero = false;
      const ComplexNumber reciprocal = complexDiv(ComplexNumber{1.0, 0.0}, input, byZero);
      return complexAcosh(reciprocal, out, error);
    }
    case FunctionId::Acsch: {
      if (input.real == 0.0 && input.imag == 0.0) {
        error = CalcError::DivisionByZero;
        return false;
      }
      bool byZero = false;
      const ComplexNumber reciprocal = complexDiv(ComplexNumber{1.0, 0.0}, input, byZero);
      return complexAsinh(reciprocal, out, error);
    }
    case FunctionId::Acoth: {
      if (std::fabs(input.real) <= 1.0 && input.imag == 0.0) {
        error = CalcError::Domain;
        return false;
      }
      bool byZero = false;
      const ComplexNumber reciprocal = complexDiv(ComplexNumber{1.0, 0.0}, input, byZero);
      return complexAtanh(reciprocal, out, error);
    }
    default:
      error = CalcError::Unsupported;
      return false;
  }
}

bool supportsComplex(const FunctionId id) {
  switch (id) {
    case FunctionId::Sqrt:
    case FunctionId::Exp:
    case FunctionId::Ln:
    case FunctionId::Log10:
    case FunctionId::Log2:
    case FunctionId::Sin:
    case FunctionId::Cos:
    case FunctionId::Tan:
    case FunctionId::Asin:
    case FunctionId::Acos:
    case FunctionId::Atan:
    case FunctionId::Sinh:
    case FunctionId::Cosh:
    case FunctionId::Tanh:
    case FunctionId::Asinh:
    case FunctionId::Acosh:
    case FunctionId::Atanh:
    case FunctionId::Sec:
    case FunctionId::Csc:
    case FunctionId::Cot:
    case FunctionId::Sech:
    case FunctionId::Csch:
    case FunctionId::Coth:
    case FunctionId::Asech:
    case FunctionId::Acsch:
    case FunctionId::Acoth:
      return true;
    default:
      return false;
  }
}

bool canFallbackComplex(const FunctionId id) {
  switch (id) {
    case FunctionId::Sqrt:
    case FunctionId::Ln:
    case FunctionId::Log10:
    case FunctionId::Log2:
    case FunctionId::Asin:
    case FunctionId::Acos:
    case FunctionId::Acosh:
    case FunctionId::Atanh:
    case FunctionId::Asech:
    case FunctionId::Acsch:
    case FunctionId::Acoth:
      return true;
    default:
      return false;
  }
}

bool parseUnitArgument(const Value& value, UnitQuantity& out, ValueWorkspace& workspace) {
  if (value.kind != ValueKind::Unit) return false;
  const UnitQuantity* quantity = workspace.unitAt(value.payload.handle);
  if (quantity == nullptr) return false;
  out = *quantity;
  return true;
}

}  // namespace

bool scalarToDouble(const Value& value, double& out, CalcError& error) {
  error = CalcError::None;
  switch (value.kind) {
    case ValueKind::Real:
      out = value.payload.real;
      return true;
    case ValueKind::Rational:
      if (!rationalIsValid(value.payload.rational)) {
        error = CalcError::Domain;
        return false;
      }
      out = rationalToDouble(value.payload.rational);
      return true;
    case ValueKind::Complex:
      if (value.payload.complex.imag != 0.0) {
        error = CalcError::Domain;
        return false;
      }
      out = value.payload.complex.real;
      return true;
    case ValueKind::Bool:
      out = value.payload.boolean ? 1.0 : 0.0;
      return true;
    default:
      error = CalcError::Unsupported;
      return false;
  }
}

bool valueToComplex(const Value& value, ComplexNumber& out, CalcError& error) {
  error = CalcError::None;
  switch (value.kind) {
    case ValueKind::Complex:
      out = value.payload.complex;
      return true;
    case ValueKind::Real:
      out = ComplexNumber{value.payload.real, 0.0};
      return true;
    case ValueKind::Rational:
      out = ComplexNumber{rationalToDouble(value.payload.rational), 0.0};
      return true;
    case ValueKind::Bool:
      out = ComplexNumber{value.payload.boolean ? 1.0 : 0.0, 0.0};
      return true;
    default:
      error = CalcError::Unsupported;
      return false;
  }
}

bool makeComplexResult(const ComplexNumber& value, Value& out, CalcError& error) {
  if (!std::isfinite(value.real) || !std::isfinite(value.imag)) {
    error = (std::isnan(value.real) || std::isnan(value.imag)) ? CalcError::Domain : CalcError::Overflow;
    return false;
  }
  error = CalcError::None;
  if (value.imag == 0.0) {
    out = Value::real(value.real);
  } else {
    out = Value::complex(value);
  }
  return true;
}

bool convertUnitValue(const Value& source, const Value& target, ValueWorkspace& workspace, Value& out,
                      CalcError& error) {
  const UnitQuantity* sourceQuantity =
      source.kind == ValueKind::Unit ? workspace.unitAt(source.payload.handle) : nullptr;
  const UnitQuantity* targetQuantity =
      target.kind == ValueKind::Unit ? workspace.unitAt(target.payload.handle) : nullptr;
  if (sourceQuantity == nullptr || targetQuantity == nullptr) {
    error = CalcError::UnitMismatch;
    return false;
  }
  if (!unitDimsCompatible(sourceQuantity->dims, targetQuantity->dims)) {
    error = CalcError::UnitMismatch;
    return false;
  }
  UnitQuantity result = *sourceQuantity;
  result.numUnit = targetQuantity->numUnit;
  result.denUnit = targetQuantity->denUnit;
  result.displayScale = targetQuantity->displayScale;
  for (int i = 0; i < kUnitDimensionCount; ++i) result.dims[i] = targetQuantity->dims[i];
  out = workspace.makeUnitValue(result);
  if (out.kind == ValueKind::Invalid) {
    error = CalcError::TooComplex;
    return false;
  }
  error = CalcError::None;
  return true;
}

int64_t integerFromValue(const Value& value, bool& ok) {
  int64_t out = 0;
  ok = valueIsInteger(value, out);
  return out;
}

namespace {

int countChain(const Ast& ast, uint8_t first) {
  int count = 0;
  for (uint8_t cursor = first; cursor != kNoNode && cursor < ast.count; cursor = ast.nodes[cursor].next) ++count;
  return count;
}

bool evaluateList(const Ast& ast, const Node& node, EvalContext& context, Value& value, ErrorInfo& error) {
  const int count = countChain(ast, node.a);
  if (count > kMaxListLength) {
    error = ErrorInfo{CalcError::TooComplex, node.position};
    return false;
  }
  value = context.workspace.makeListValue(count);
  if (value.kind == ValueKind::Invalid) {
    error = ErrorInfo{CalcError::TooComplex, node.position};
    return false;
  }
  ValueList* list = context.workspace.listAt(value.payload.handle);
  if (list == nullptr) {
    error = ErrorInfo{CalcError::TooComplex, node.position};
    return false;
  }
  int index = 0;
  for (uint8_t cursor = node.a; cursor != kNoNode && cursor < ast.count; cursor = ast.nodes[cursor].next) {
    if (index >= list->length) break;
    if (!evaluateValueNode(ast, cursor, context, list->values()[index], error)) return false;
    ++index;
  }
  return true;
}

bool evaluateMatrix(const Ast& ast, const Node& node, EvalContext& context, Value& value, ErrorInfo& error) {
  int rows = 0;
  int cols = -1;
  for (uint8_t row = node.a; row != kNoNode && row < ast.count; row = ast.nodes[row].next) {
    const Node& rowNode = ast.nodes[row];
    const int rowCols = countChain(ast, rowNode.a);
    if (rowCols <= 0 || rowCols > kMaxMatrixDim) {
      error = ErrorInfo{rowCols <= 0 ? CalcError::Syntax : CalcError::TooComplex, rowNode.position};
      return false;
    }
    if (cols < 0) cols = rowCols;
    if (rowCols != cols) {
      error = ErrorInfo{CalcError::DimensionMismatch, rowNode.position};
      return false;
    }
    ++rows;
    if (rows > kMaxMatrixDim) {
      error = ErrorInfo{CalcError::TooComplex, node.position};
      return false;
    }
  }
  if (rows <= 0 || cols <= 0) {
    error = ErrorInfo{CalcError::Syntax, node.position};
    return false;
  }
  value = context.workspace.makeMatrixValue(rows, cols);
  if (value.kind == ValueKind::Invalid) {
    error = ErrorInfo{CalcError::TooComplex, node.position};
    return false;
  }
  ValueMatrix* matrix = context.workspace.matrixAt(value.payload.handle);
  if (matrix == nullptr) {
    error = ErrorInfo{CalcError::TooComplex, node.position};
    return false;
  }
  int rowIndex = 0;
  for (uint8_t row = node.a; row != kNoNode && row < ast.count; row = ast.nodes[row].next) {
    int colIndex = 0;
    for (uint8_t elem = ast.nodes[row].a; elem != kNoNode && elem < ast.count; elem = ast.nodes[elem].next) {
      if (rowIndex >= matrix->rows || colIndex >= matrix->cols) break;
      if (!evaluateValueNode(ast, elem, context, matrix->values()[rowIndex * matrix->cols + colIndex], error)) {
        return false;
      }
      ++colIndex;
    }
    ++rowIndex;
  }
  return true;
}

bool callComplexBuiltin(const FunctionId id, const Value* args, const int argc, EvalContext& context, Value& value,
                        CalcError& error) {
  error = CalcError::None;
  if (argc < 1) {
    error = CalcError::ArgumentCount;
    return false;
  }
  if (id == FunctionId::Re || id == FunctionId::Im || id == FunctionId::Conj || id == FunctionId::Arg ||
      id == FunctionId::Polar) {
    ComplexNumber z{};
    if (!valueToComplex(args[0], z, error)) return false;
    switch (id) {
      case FunctionId::Re:
        value = Value::real(z.real);
        return true;
      case FunctionId::Im:
        value = Value::real(z.imag);
        return true;
      case FunctionId::Conj:
        return makeComplexResult(complexConj(z), value, error);
      case FunctionId::Arg:
        value = Value::real(complexArg(z));
        return true;
      case FunctionId::Polar: {
        value = context.workspace.makeListValue(2);
        if (value.kind == ValueKind::Invalid) {
          error = CalcError::TooComplex;
          return false;
        }
        ValueList* list = context.workspace.listAt(value.payload.handle);
        list->values()[0] = Value::real(complexAbs(z));
        list->values()[1] = Value::real(complexArg(z));
        return true;
      }
      default:
        break;
    }
  }
  if (id == FunctionId::Abs) {
    ComplexNumber z{};
    if (!valueToComplex(args[0], z, error)) return false;
    value = Value::real(complexAbs(z));
    return true;
  }
  if (!supportsComplex(id)) {
    error = CalcError::Unsupported;
    return false;
  }
  ComplexNumber input{};
  if (!valueToComplex(args[0], input, error)) return false;
  ComplexNumber result{};
  if (!complexFunction(id, input, result, error)) return false;
  return makeComplexResult(result, value, error);
}

__attribute__((noinline)) bool evaluateCall(const Ast& ast, const Node& node, EvalContext& context, Value& value,
                                            ErrorInfo& error) {
  const FunctionId id = static_cast<FunctionId>(node.op);
  if (id == FunctionId::Solve) {
    error = ErrorInfo{CalcError::Unsupported, node.position};
    return false;
  }
  if (id == FunctionId::Re || id == FunctionId::Im || id == FunctionId::Conj || id == FunctionId::Arg ||
      id == FunctionId::Polar) {
    Value arg;
    if (node.a == kNoNode || !evaluateValueNode(ast, node.a, context, arg, error)) {
      if (error.code == CalcError::None) error = ErrorInfo{CalcError::ArgumentCount, node.position};
      return false;
    }
    CalcError code = CalcError::None;
    if (!callComplexBuiltin(id, &arg, 1, context, value, code)) {
      error = ErrorInfo{code, node.position};
      return false;
    }
    return true;
  }

  uint8_t argNodes[kMaxEvaluateCallArgs] = {};
  int nodeCount = 0;
  for (uint8_t arg = node.a; arg != kNoNode; arg = ast.nodes[arg].next) {
    if (nodeCount >= kMaxEvaluateCallArgs) {
      error = ErrorInfo{CalcError::ArgumentCount, node.position};
      return false;
    }
    argNodes[nodeCount++] = arg;
  }
  const bool casCall = id == FunctionId::Simplify || id == FunctionId::Expand || id == FunctionId::Factor ||
                       id == FunctionId::Diff || id == FunctionId::Integrate;
  if (casCall) {
    if (nodeCount < 1 || nodeCount > 2) {
      error = ErrorInfo{CalcError::ArgumentCount, node.position};
      return false;
    }
    CasWorkspace& cas = context.workspace.cas;
    const uint16_t root = casFromAst(ast, argNodes[0], cas);
    if (root == kCasInvalid) {
      error = ErrorInfo{CalcError::Unsupported, node.position};
      return false;
    }
    char variable[kMaxNameLength + 1] = "x";
    if (nodeCount >= 2) {
      if (argNodes[1] >= ast.count || ast.nodes[argNodes[1]].kind != NodeKind::Variable) {
        error = ErrorInfo{CalcError::InvalidVariable, node.position};
        return false;
      }
      const Node& variableNode = ast.nodes[argNodes[1]];
      if (variableNode.nameLength > 0) {
        const char* name = astName(ast, variableNode.nameOffset, variableNode.nameLength);
        const int length = variableNode.nameLength < kMaxNameLength ? variableNode.nameLength : kMaxNameLength;
        std::memcpy(variable, name, static_cast<size_t>(length));
        variable[length] = '\0';
      }
    }
    uint16_t outNode = kCasInvalid;
    bool ok = false;
    if (id == FunctionId::Simplify) {
      ok = casSimplify(cas, root, cas, outNode);
    } else if (id == FunctionId::Expand) {
      ok = casExpand(cas, root, cas, outNode);
    } else if (id == FunctionId::Factor) {
      ok = casFactor(cas, root, cas, outNode);
    } else if (id == FunctionId::Diff) {
      ok = casDifferentiate(cas, root, variable, cas, outNode);
    } else {
      ok = casIntegrate(cas, root, variable, cas, outNode);
    }
    if (!ok || outNode == kCasInvalid) {
      error = ErrorInfo{CalcError::Unsupported, node.position};
      return false;
    }
    value = Value::handle(ValueKind::Symbolic, outNode);
    return true;
  }
  bool calculusCall =
      id == FunctionId::Deriv || id == FunctionId::NDeriv || id == FunctionId::Integral || id == FunctionId::Limit;
  if ((id == FunctionId::Sum || id == FunctionId::Prod) && nodeCount == 4 && argNodes[1] < ast.count &&
      ast.nodes[argNodes[1]].kind == NodeKind::Variable) {
    calculusCall = true;
  }
  if (calculusCall) {
    if (nodeCount < 1) {
      error = ErrorInfo{CalcError::ArgumentCount, node.position};
      return false;
    }
    ErrorInfo calculusError;
    if (!evaluateCalculusBuiltin(id, ast, argNodes[0], nodeCount, context, value, calculusError)) {
      error = calculusError;
      return false;
    }
    return true;
  }

  Value args[kMaxEvaluateCallArgs];
  int argc = 0;
  for (int i = 0; i < nodeCount; ++i) {
    if (!evaluateValueNode(ast, argNodes[i], context, args[argc], error)) return false;
    ++argc;
  }

  bool hasComplex = false;
  for (int i = 0; i < argc; ++i) {
    if (args[i].kind == ValueKind::Complex) hasComplex = true;
  }
  if (id == FunctionId::Abs && argc == 1 && hasComplex) {
    CalcError code = CalcError::None;
    if (!callComplexBuiltin(id, args, argc, context, value, code)) {
      error = ErrorInfo{code, node.position};
      return false;
    }
    return true;
  }
  if (hasComplex && supportsComplex(id) && argc == 1) {
    CalcError code = CalcError::None;
    if (!callComplexBuiltin(id, args, argc, context, value, code)) {
      error = ErrorInfo{code, node.position};
      return false;
    }
    return true;
  }
  if (hasComplex) {
    error = ErrorInfo{CalcError::Domain, node.position};
    return false;
  }

  // Bitwise/logical function forms.
  if (id == FunctionId::And || id == FunctionId::Or || id == FunctionId::Xor) {
    if (argc < 2) {
      error = ErrorInfo{CalcError::ArgumentCount, node.position};
      return false;
    }
    const BinaryOp op = id == FunctionId::And  ? BinaryOp::LogicalAnd
                        : id == FunctionId::Or ? BinaryOp::LogicalOr
                                               : BinaryOp::LogicalXor;
    Value accumulator = args[0];
    for (int i = 1; i < argc; ++i) {
      CalcError code = CalcError::None;
      Value next;
      if (!applyScalarBinary(op, accumulator, args[i], next, code)) {
        error = ErrorInfo{code, node.position};
        return false;
      }
      accumulator = next;
    }
    value = accumulator;
    return true;
  }

  const auto inRange = [](const FunctionId value, const FunctionId first, const FunctionId last) {
    return static_cast<int>(value) >= static_cast<int>(first) && static_cast<int>(value) <= static_cast<int>(last);
  };
  if (id == FunctionId::Convert) {
    if (argc != 3) {
      error = ErrorInfo{CalcError::ArgumentCount, node.position};
      return false;
    }
    double scalar = 0.0;
    CalcError code = CalcError::None;
    if (!scalarToDouble(args[0], scalar, code)) {
      error = ErrorInfo{code, node.position};
      return false;
    }
    const UnitQuantity* from =
        args[1].kind == ValueKind::Unit ? context.workspace.unitAt(args[1].payload.handle) : nullptr;
    const UnitQuantity* target =
        args[2].kind == ValueKind::Unit ? context.workspace.unitAt(args[2].payload.handle) : nullptr;
    if (from == nullptr || target == nullptr) {
      error = ErrorInfo{CalcError::UnitMismatch, node.position};
      return false;
    }
    UnitQuantity source = *from;
    const UnitDef* def = from->numUnit != 0 && from->denUnit == 0 ? unitById(from->numUnit) : nullptr;
    if (def != nullptr && def->offset != 0.0) {
      source.siValue = unitToSI(scalar, *def);
    } else if (def != nullptr) {
      source.siValue = scalar * def->scale;
    } else {
      source.siValue = scalar * from->siValue;
    }
    Value sourceValue = context.workspace.makeUnitValue(source);
    if (sourceValue.kind == ValueKind::Invalid) {
      error = ErrorInfo{CalcError::TooComplex, node.position};
      return false;
    }
    if (!convertUnitValue(sourceValue, args[2], context.workspace, value, code)) {
      error = ErrorInfo{code, node.position};
      return false;
    }
    return true;
  }
  if (id == FunctionId::Not || id == FunctionId::Shl || id == FunctionId::Shr || id == FunctionId::RotL ||
      id == FunctionId::RotR) {
    if (argc < 1 || argc > 2) {
      error = ErrorInfo{CalcError::ArgumentCount, node.position};
      return false;
    }
    int64_t a = 0;
    bool ok = false;
    a = integerFromValue(args[0], ok);
    if (!ok) {
      error = ErrorInfo{CalcError::Domain, node.position};
      return false;
    }
    if (id == FunctionId::Not) {
      value = Value::rational(RationalNumber{~a, 1});
      return true;
    }
    if (argc != 2) {
      error = ErrorInfo{CalcError::ArgumentCount, node.position};
      return false;
    }
    int64_t b = integerFromValue(args[1], ok);
    if (!ok || b < 0 || b >= 64) {
      error = ErrorInfo{CalcError::Domain, node.position};
      return false;
    }
    int64_t result = 0;
    if (id == FunctionId::Shl) result = static_cast<int64_t>(static_cast<uint64_t>(a) << b);
    if (id == FunctionId::Shr) result = a >> b;
    if (id == FunctionId::RotL) {
      const uint64_t bits = static_cast<uint64_t>(a);
      result = static_cast<int64_t>((bits << b) | (bits >> (64 - b)));
    }
    if (id == FunctionId::RotR) {
      const uint64_t bits = static_cast<uint64_t>(a);
      result = static_cast<int64_t>((bits >> b) | (bits << (64 - b)));
    }
    value = Value::rational(RationalNumber{result, 1});
    return true;
  }
  if (inRange(id, FunctionId::Det, FunctionId::Norm)) {
    CalcError code = CalcError::None;
    if (!matrixBuiltin(id, args, argc, context.workspace, value, code)) {
      error = ErrorInfo{code, node.position};
      return false;
    }
    return true;
  }
  if (inRange(id, FunctionId::Mean, FunctionId::AmortRow) || id == FunctionId::Sum || id == FunctionId::Prod) {
    CalcError code = CalcError::None;
    if (!statsBuiltin(id, args, argc, context.workspace, value, code)) {
      error = ErrorInfo{code, node.position};
      return false;
    }
    return true;
  }
  if (inRange(id, FunctionId::Hex, FunctionId::Beta) || id == FunctionId::Not) {
    CalcError code = CalcError::None;
    if (!numberTheoryBuiltin(id, args, argc, context.workspace, context.format, value, code)) {
      error = ErrorInfo{code, node.position};
      return false;
    }
    return true;
  }
  double doubles[kMaxEvaluateCallArgs] = {};
  for (int i = 0; i < argc; ++i) {
    CalcError code = CalcError::None;
    if (!scalarToDouble(args[i], doubles[i], code)) {
      // List/matrix/unit/stats handlers are added by their modules; plain scalar
      // dispatch rejects unsupported value kinds cleanly.
      error = ErrorInfo{code, node.position};
      return false;
    }
  }
  const FunctionId oldLimit = FunctionId::Acoth;
  if (static_cast<int>(id) <= static_cast<int>(oldLimit)) {
    CalcError code = CalcError::None;
    double result = 0.0;
    if (callBuiltin(id, doubles, argc, context.angleMode, context.rngState, result, code)) {
      value = Value::real(result);
      return true;
    }
    if (canFallbackComplex(id) && argc == 1) {
      CalcError complexCode = CalcError::None;
      Value complexValue;
      if (callComplexBuiltin(id, args, 1, context, complexValue, complexCode)) {
        value = complexValue;
        return true;
      }
    }
    error = ErrorInfo{code, node.position};
    return false;
  }
  error = ErrorInfo{CalcError::Unsupported, node.position};
  return false;
}

__attribute__((noinline)) bool evaluateUserCall(const Ast& ast, const Node& node, EvalContext& context, Value& value,
                                                ErrorInfo& error) {
  const char* name = astName(ast, node.nameOffset, node.nameLength);
  if (name == nullptr) {
    error = ErrorInfo{CalcError::UnknownFunction, node.position};
    return false;
  }
  Value args[kMaxEvaluateCallArgs];
  int argc = 0;
  for (uint8_t arg = node.a; arg != kNoNode; arg = ast.nodes[arg].next) {
    if (argc >= kMaxEvaluateCallArgs) {
      error = ErrorInfo{CalcError::ArgumentCount, node.position};
      return false;
    }
    if (!evaluateValueNode(ast, arg, context, args[argc], error)) return false;
    ++argc;
  }
  UserFunction* function = context.findFunction(name, node.nameLength);
  if (function == nullptr) {
    Value variableValue;
    if (argc == 1 && context.getVariableValue(name, node.nameLength, 0, variableValue)) {
      CalcError code = CalcError::None;
      if (!applyScalarBinary(BinaryOp::Multiply, variableValue, args[0], value, code)) {
        error = ErrorInfo{code, node.position};
        return false;
      }
      return true;
    }
    error = ErrorInfo{CalcError::UnknownFunction, node.position};
    return false;
  }
  if (argc != function->paramCount) {
    error = ErrorInfo{CalcError::ArgumentCount, node.position};
    return false;
  }
  if (context.userCallDepth >= kMaxUserCallDepth) {
    error = ErrorInfo{CalcError::TooComplex, node.position};
    return false;
  }
  if (context.functionFrames.data() == nullptr && !context.functionFrames.allocate(kMaxUserCallDepth)) {
    error = ErrorInfo{CalcError::TooComplex, node.position};
    return false;
  }
  struct SavedVariable {
    int index = -1;
    bool existed = false;
    Value previous;
  } saved[kMaxFunctionParams];
  for (int i = 0; i < function->paramCount; ++i) {
    const char* paramName = function->params[i];
    const int paramLength = static_cast<int>(std::strlen(paramName));
    Variable* existing = context.findVariable(paramName, paramLength, 0);
    if (existing != nullptr) {
      saved[i].index = static_cast<int>(existing - context.variables);
      saved[i].existed = true;
      saved[i].previous = existing->value;
      existing->value = args[i];
    } else {
      if (context.variableCount >= kMaxVariables) {
        for (int j = i - 1; j >= 0; --j) {
          if (!saved[j].existed && saved[j].index == context.variableCount - 1)
            --context.variableCount;
          else if (saved[j].existed)
            context.variables[saved[j].index].value = saved[j].previous;
        }
        error = ErrorInfo{CalcError::TooManyVariables, node.position};
        return false;
      }
      saved[i].index = context.variableCount;
      saved[i].existed = false;
      Variable& variable = context.variables[context.variableCount++];
      variable = Variable{};
      std::memcpy(variable.name, paramName, static_cast<size_t>(paramLength));
      variable.name[paramLength] = '\0';
      variable.value = args[i];
    }
  }
  ParsedStatement statement;
  const uint8_t frame = context.userCallDepth++;
  Ast& frameAst = context.functionFrames.data()[frame];
  bool ok = parseStatement(function->body, static_cast<int>(std::strlen(function->body)), frameAst, statement);
  if (ok && statement.kind != StatementKind::Expression) {
    ok = false;
    statement.error = ErrorInfo{CalcError::Syntax, -1};
  }
  bool resultOk = false;
  if (ok) {
    ErrorInfo localError;
    resultOk = evaluateValueNode(frameAst, statement.root, context, value, localError);
    if (!resultOk) error = localError;
  } else {
    error = statement.error;
  }
  --context.userCallDepth;
  for (int i = function->paramCount - 1; i >= 0; --i) {
    if (saved[i].existed) {
      context.variables[saved[i].index].value = saved[i].previous;
    } else if (saved[i].index == context.variableCount - 1) {
      --context.variableCount;
    }
  }
  if (!resultOk) return false;
  return true;
}

}  // namespace

bool evaluateValueNode(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, Value& value, ErrorInfo& error) {
  if (context.evalDepth >= kMaxEvalDepth) {
    error = ErrorInfo{CalcError::TooComplex, 0};
    return false;
  }
  struct DepthGuard {
    uint8_t& depth;
    explicit DepthGuard(uint8_t& d) : depth(d) { ++depth; }
    ~DepthGuard() { --depth; }
  } guard(context.evalDepth);
  if (nodeIndex >= ast.count) {
    error = ErrorInfo{CalcError::Syntax, -1};
    return false;
  }
  const Node& node = ast.nodes[nodeIndex];
  switch (node.kind) {
    case NodeKind::Number:
      if ((node.flags & kNodeExact) != 0) {
        value = Value::rational(node.data.rational);
      } else {
        value = Value::real(node.data.number);
      }
      return true;
    case NodeKind::Variable: {
      const char* name = astName(ast, node.nameOffset, node.nameLength);
      if (context.getVariableValue(name, node.nameLength, node.symbol, value)) return true;
      if (name != nullptr) {
        UnitDef unit;
        uint16_t unitId = 0;
        if (unitFromName(name, node.nameLength, unit, unitId)) {
          const double marker = unitToSI(1.0, unit);
          const UnitQuantity quantity = makeUnitQuantity(marker, unit, unitId);
          value = context.workspace.makeUnitValue(quantity);
          if (value.kind == ValueKind::Invalid) {
            error = ErrorInfo{CalcError::TooComplex, node.position};
            return false;
          }
          return true;
        }
      }
      PhysicalConstant constant;
      if (name != nullptr && lookupPhysicalConstant(name, node.nameLength, constant)) {
        const UnitQuantity quantity = makeConstantQuantity(constant);
        value = context.workspace.makeUnitValue(quantity);
        if (value.kind == ValueKind::Invalid) {
          error = ErrorInfo{CalcError::TooComplex, node.position};
          return false;
        }
        return true;
      }
      error = ErrorInfo{CalcError::UndefinedVariable, node.position};
      return false;
    }
    case NodeKind::Constant: {
      CalcError code = CalcError::None;
      switch (static_cast<ConstantId>(node.op)) {
        case ConstantId::Pi:
          value = Value::real(kPi);
          return true;
        case ConstantId::E:
          value = Value::real(kE);
          return true;
        case ConstantId::Tau:
          value = Value::real(2.0 * kPi);
          return true;
        case ConstantId::Inf:
          value = Value::real(std::numeric_limits<double>::infinity());
          return true;
        case ConstantId::Ans:
          if (context.ansValue.kind != ValueKind::Invalid) {
            value = context.ansValue;
          } else {
            value = Value::real(context.ans);
          }
          return true;
        case ConstantId::ImaginaryUnit:
          value = Value::complex(ComplexNumber{0.0, 1.0});
          return true;
        case ConstantId::True:
          value = Value::boolean(true);
          return true;
        case ConstantId::False:
          value = Value::boolean(false);
          return true;
        case ConstantId::Count:
          break;
      }
      error = ErrorInfo{code == CalcError::None ? CalcError::Syntax : code, node.position};
      return false;
    }
    case NodeKind::Unary: {
      Value child;
      if (!evaluateValueNode(ast, node.a, context, child, error)) return false;
      CalcError code = CalcError::None;
      switch (static_cast<UnaryOp>(node.op)) {
        case UnaryOp::Negate:
          if (child.kind == ValueKind::Rational) {
            RationalNumber result{};
            if (rationalNegate(child.payload.rational, result)) {
              value = Value::rational(result);
              return true;
            }
            value = Value::real(-rationalToDouble(child.payload.rational));
            return true;
          }
          if (child.kind == ValueKind::Complex) {
            value = Value::complex(complexNeg(child.payload.complex));
            return true;
          }
          if (child.kind == ValueKind::Unit) {
            const UnitQuantity* quantity = context.workspace.unitAt(child.payload.handle);
            if (quantity == nullptr) {
              error = ErrorInfo{CalcError::Domain, node.position};
              return false;
            }
            UnitQuantity result = *quantity;
            result.siValue = -result.siValue;
            value = context.workspace.makeUnitValue(result);
            if (value.kind == ValueKind::Invalid) {
              error = ErrorInfo{CalcError::TooComplex, node.position};
              return false;
            }
            return true;
          }
          {
            double number = 0.0;
            if (!scalarToDouble(child, number, code)) {
              error = ErrorInfo{code, node.position};
              return false;
            }
            value = Value::real(-number);
            return true;
          }
        case UnaryOp::Factorial: {
          int64_t n = 0;
          if (!valueIsInteger(child, n) || n < 0) {
            error = ErrorInfo{CalcError::Domain, node.position};
            return false;
          }
          if (n > 170) {
            error = ErrorInfo{CalcError::Overflow, node.position};
            return false;
          }
          double out = 1.0;
          RationalNumber exact{1, 1};
          bool exactOk = true;
          for (int64_t i = 2; i <= n; ++i) {
            out *= static_cast<double>(i);
            if (exactOk) exactOk = rationalMul(exact, RationalNumber{i, 1}, exact);
          }
          value = exactOk ? Value::rational(exact) : Value::real(out);
          return true;
        }
        case UnaryOp::Percent:
          if (child.kind == ValueKind::Rational) {
            RationalNumber result{};
            if (rationalDiv(child.payload.rational, RationalNumber{100, 1}, result)) {
              value = Value::rational(result);
              return true;
            }
          }
          {
            double number = 0.0;
            if (!scalarToDouble(child, number, code)) {
              error = ErrorInfo{code, node.position};
              return false;
            }
            value = Value::real(number / 100.0);
            return true;
          }
        case UnaryOp::Not:
          if (child.kind == ValueKind::Bool) {
            value = Value::boolean(!child.payload.boolean);
            return true;
          }
          {
            int64_t a = 0;
            if (!valueIsInteger(child, a)) {
              error = ErrorInfo{CalcError::Domain, node.position};
              return false;
            }
            value = Value::rational(RationalNumber{~a, 1});
            return true;
          }
      }
      error = ErrorInfo{CalcError::Syntax, node.position};
      return false;
    }
    case NodeKind::Binary: {
      Value left;
      Value right;
      if (!evaluateValueNode(ast, node.a, context, left, error)) return false;
      if (!evaluateValueNode(ast, node.b, context, right, error)) return false;
      const BinaryOp op = static_cast<BinaryOp>(node.op);
      CalcError code = CalcError::None;
      if (left.kind == ValueKind::List || right.kind == ValueKind::List || left.kind == ValueKind::Matrix ||
          right.kind == ValueKind::Matrix) {
        if (collectionBinary(op, left, right, context.workspace, value, code)) {
          if (code != CalcError::None) {
            error = ErrorInfo{code, node.position};
            return false;
          }
          return true;
        }
      }
      if ((left.kind == ValueKind::Unit || right.kind == ValueKind::Unit)) {
        if (!unitArithmetic(op, left, right, context.workspace, value, code)) {
          error = ErrorInfo{code, node.position};
          return false;
        }
        return true;
      }
      if (!applyScalarBinary(op, left, right, value, code)) {
        error = ErrorInfo{code, node.position};
        return false;
      }
      return true;
    }
    case NodeKind::Relation: {
      Value left;
      Value right;
      if (!evaluateValueNode(ast, node.a, context, left, error)) return false;
      if (!evaluateValueNode(ast, node.b, context, right, error)) return false;
      double a = 0.0;
      double b = 0.0;
      CalcError code = CalcError::None;
      if (left.kind == ValueKind::Complex && right.kind == ValueKind::Complex) {
        const RelationOp op = static_cast<RelationOp>(node.op);
        if (op == RelationOp::Equal || op == RelationOp::NotEqual) {
          const bool equal = left.payload.complex.real == right.payload.complex.real &&
                             left.payload.complex.imag == right.payload.complex.imag;
          value = Value::boolean(op == RelationOp::Equal ? equal : !equal);
          return true;
        }
        error = ErrorInfo{CalcError::Domain, node.position};
        return false;
      }
      if (!scalarToDouble(left, a, code) || !scalarToDouble(right, b, code)) {
        error = ErrorInfo{code, node.position};
        return false;
      }
      bool result = false;
      switch (static_cast<RelationOp>(node.op)) {
        case RelationOp::Equal:
          result = std::fabs(a - b) <= 1e-12 * (1.0 + std::fabs(a) + std::fabs(b));
          break;
        case RelationOp::Less:
          result = a < b;
          break;
        case RelationOp::Greater:
          result = a > b;
          break;
        case RelationOp::LessEqual:
          result = a <= b;
          break;
        case RelationOp::GreaterEqual:
          result = a >= b;
          break;
        case RelationOp::NotEqual:
          result = std::fabs(a - b) > 1e-12 * (1.0 + std::fabs(a) + std::fabs(b));
          break;
      }
      value = Value::boolean(result);
      return true;
    }
    case NodeKind::Convert: {
      Value source;
      Value target;
      if (!evaluateValueNode(ast, node.a, context, source, error)) return false;
      if (!evaluateValueNode(ast, node.b, context, target, error)) return false;
      CalcError code = CalcError::None;
      if (!convertUnitValue(source, target, context.workspace, value, code)) {
        error = ErrorInfo{code, node.position};
        return false;
      }
      return true;
    }
    case NodeKind::Index: {
      Value container;
      Value indexValue;
      if (!evaluateValueNode(ast, node.a, context, container, error)) return false;
      if (!evaluateValueNode(ast, node.b, context, indexValue, error)) return false;
      int64_t index = 0;
      bool ok = false;
      index = integerFromValue(indexValue, ok);
      if (!ok) {
        error = ErrorInfo{CalcError::Domain, node.position};
        return false;
      }
      if (container.kind == ValueKind::List) {
        ValueList* list = context.workspace.listAt(container.payload.handle);
        if (list == nullptr || index < 1 || index > list->length) {
          error = ErrorInfo{CalcError::Domain, node.position};
          return false;
        }
        value = list->values()[index - 1];
        return true;
      }
      if (container.kind == ValueKind::Matrix) {
        ValueMatrix* matrix = context.workspace.matrixAt(container.payload.handle);
        if (matrix == nullptr || index < 1 || index > matrix->rows * matrix->cols) {
          error = ErrorInfo{CalcError::Domain, node.position};
          return false;
        }
        value = matrix->values()[index - 1];
        return true;
      }
      error = ErrorInfo{CalcError::Unsupported, node.position};
      return false;
    }
    case NodeKind::Slice: {
      Value container;
      if (!evaluateValueNode(ast, node.a, context, container, error)) return false;
      if (container.kind != ValueKind::List) {
        error = ErrorInfo{CalcError::Unsupported, node.position};
        return false;
      }
      const ValueList* list = context.workspace.listAt(container.payload.handle);
      if (list == nullptr) {
        error = ErrorInfo{CalcError::Domain, node.position};
        return false;
      }
      int64_t start = 1;
      int64_t end = list->length;
      if (node.b != kNoNode) {
        Value startValue;
        if (!evaluateValueNode(ast, node.b, context, startValue, error)) return false;
        bool ok = false;
        start = integerFromValue(startValue, ok);
        if (!ok) {
          error = ErrorInfo{CalcError::Domain, node.position};
          return false;
        }
      }
      if (node.symbol != kNoNode) {
        Value endValue;
        if (!evaluateValueNode(ast, static_cast<uint8_t>(node.symbol), context, endValue, error)) return false;
        bool ok = false;
        end = integerFromValue(endValue, ok);
        if (!ok) {
          error = ErrorInfo{CalcError::Domain, node.position};
          return false;
        }
      }
      if (start < 1) start = 1;
      if (end > list->length) end = list->length;
      if (start > end) {
        error = ErrorInfo{CalcError::Domain, node.position};
        return false;
      }
      const int count = static_cast<int>(end - start + 1);
      value = context.workspace.makeListValue(count);
      if (value.kind == ValueKind::Invalid) {
        error = ErrorInfo{CalcError::TooComplex, node.position};
        return false;
      }
      ValueList* result = context.workspace.listAt(value.payload.handle);
      for (int i = 0; i < count; ++i) result->values()[i] = list->values()[start - 1 + i];
      return true;
    }
    case NodeKind::List:
      return evaluateList(ast, node, context, value, error);
    case NodeKind::Matrix:
      return evaluateMatrix(ast, node, context, value, error);
    case NodeKind::UserCall:
      return evaluateUserCall(ast, node, context, value, error);
    case NodeKind::Call:
      return evaluateCall(ast, node, context, value, error);
  }
  error = ErrorInfo{CalcError::Syntax, node.position};
  return false;
}

}  // namespace calc
