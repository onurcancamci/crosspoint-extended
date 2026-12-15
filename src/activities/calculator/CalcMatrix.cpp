#include "CalcMatrix.h"

#include <cmath>
#include <cstring>

#include "CalcArena.h"
#include "CalcComplex.h"
#include "CalcEval.h"
#include "CalcRational.h"

namespace calc {
namespace {

bool elementToComplex(const Value& value, ComplexNumber& out) {
  CalcError error = CalcError::None;
  return valueToComplex(value, out, error);
}

bool complexToElement(const ComplexNumber& value, Value& out) {
  CalcError error = CalcError::None;
  return makeComplexResult(value, out, error);
}

bool matrixElement(const ValueMatrix& matrix, const int row, const int col) {
  return row >= 0 && row < matrix.rows && col >= 0 && col < matrix.cols;
}

bool parallelScalar(const Value& value, ComplexNumber& out) { return elementToComplex(value, out); }

bool sameDimensions(const ValueMatrix& a, const ValueMatrix& b) { return a.rows == b.rows && a.cols == b.cols; }

void complexSwap(ComplexNumber& a, ComplexNumber& b) {
  const ComplexNumber temp = a;
  a = b;
  b = temp;
}

bool invertOrSolve(const ValueMatrix& input, const bool invert, const ValueMatrix* rhs, ValueWorkspace& workspace,
                   Value& out, CalcError& error) {
  const int n = input.rows;
  if (n != input.cols) {
    error = CalcError::DimensionMismatch;
    return false;
  }
  if (rhs != nullptr && rhs->rows != n) {
    error = CalcError::DimensionMismatch;
    return false;
  }
  if (n <= 0 || n > kMaxMatrixDim) {
    error = CalcError::TooComplex;
    return false;
  }
  const int rhsCols = rhs != nullptr ? rhs->cols : (invert ? n : 0);
  const int width = n + rhsCols;
  CalcArray<ComplexNumber> augmented;
  if (!augmented.allocate(static_cast<size_t>(n) * static_cast<size_t>(width))) {
    error = CalcError::TooComplex;
    return false;
  }
  const auto aug = [&](const int row, const int col) -> ComplexNumber& { return augmented.data()[row * width + col]; };
  for (int row = 0; row < n; ++row) {
    for (int col = 0; col < n; ++col) {
      if (!elementToComplex(input.values()[row * input.cols + col], aug(row, col))) {
        error = CalcError::Domain;
        return false;
      }
    }
    if (invert) {
      for (int col = 0; col < n; ++col) aug(row, n + col) = ComplexNumber{row == col ? 1.0 : 0.0, 0.0};
    } else if (rhs != nullptr) {
      for (int col = 0; col < rhsCols; ++col) {
        if (!elementToComplex(rhs->values()[row * rhs->cols + col], aug(row, n + col))) {
          error = CalcError::Domain;
          return false;
        }
      }
    }
  }
  for (int col = 0; col < n; ++col) {
    int pivot = col;
    double best = complexAbs(aug(col, col));
    for (int row = col + 1; row < n; ++row) {
      const double magnitude = complexAbs(aug(row, col));
      if (magnitude > best) {
        best = magnitude;
        pivot = row;
      }
    }
    if (best <= 1e-12) {
      error = invert ? CalcError::NotInvertible : CalcError::SingularSystem;
      return false;
    }
    if (pivot != col) {
      for (int k = 0; k < width; ++k) complexSwap(aug(col, k), aug(pivot, k));
    }
    bool divisionByZero = false;
    const ComplexNumber pivotValue = aug(col, col);
    for (int k = col; k < width; ++k) {
      aug(col, k) = complexDiv(aug(col, k), pivotValue, divisionByZero);
      if (divisionByZero) {
        error = CalcError::NotInvertible;
        return false;
      }
    }
    for (int row = 0; row < n; ++row) {
      if (row == col) continue;
      const ComplexNumber factor = aug(row, col);
      if (factor.real == 0.0 && factor.imag == 0.0) continue;
      for (int k = col; k < width; ++k) {
        aug(row, k) = complexSub(aug(row, k), complexMul(factor, aug(col, k)));
      }
      aug(row, col) = ComplexNumber{0.0, 0.0};
    }
  }
  if (invert) {
    Value result = workspace.makeMatrixValue(n, n);
    if (result.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    ValueMatrix* matrix = workspace.matrixAt(result.payload.handle);
    if (matrix == nullptr) {
      error = CalcError::TooComplex;
      return false;
    }
    for (int row = 0; row < n; ++row) {
      for (int col = 0; col < n; ++col) {
        if (!complexToElement(aug(row, n + col), matrix->values()[row * n + col])) {
          error = CalcError::Domain;
          return false;
        }
      }
    }
    out = result;
    error = CalcError::None;
    return true;
  }
  Value result = workspace.makeMatrixValue(n, rhsCols);
  if (result.kind == ValueKind::Invalid) {
    error = CalcError::TooComplex;
    return false;
  }
  ValueMatrix* matrix = workspace.matrixAt(result.payload.handle);
  if (matrix == nullptr) {
    error = CalcError::TooComplex;
    return false;
  }
  for (int row = 0; row < n; ++row) {
    for (int col = 0; col < rhsCols; ++col) {
      if (!complexToElement(aug(row, n + col), matrix->values()[row * rhsCols + col])) {
        error = CalcError::Domain;
        return false;
      }
    }
  }
  out = result;
  error = CalcError::None;
  return true;
}

bool listOrMatrixScalarBinary(const BinaryOp op, const Value& container, const Value& scalar, const bool scalarLeft,
                              ValueWorkspace& workspace, Value& out, CalcError& error) {
  ComplexNumber scalarValue{};
  if (!elementToComplex(scalar, scalarValue)) {
    error = CalcError::Domain;
    return false;
  }
  if (container.kind == ValueKind::List) {
    const ValueList* list = workspace.listAt(container.payload.handle);
    if (list == nullptr) {
      error = CalcError::Domain;
      return false;
    }
    out = workspace.makeListValue(list->length);
    if (out.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    ValueList* result = workspace.listAt(out.payload.handle);
    for (int i = 0; i < list->length; ++i) {
      ComplexNumber item{};
      if (!elementToComplex(list->values()[i], item)) {
        error = CalcError::Domain;
        return false;
      }
      ComplexNumber combined{};
      if (op == BinaryOp::Multiply) {
        combined = complexMul(item, scalarValue);
      } else if (op == BinaryOp::Divide) {
        bool byZero = false;
        if (scalarLeft) {
          combined = complexDiv(scalarValue, item, byZero);
        } else {
          combined = complexDiv(item, scalarValue, byZero);
        }
        if (byZero) {
          error = CalcError::DivisionByZero;
          return false;
        }
      } else if (op == BinaryOp::Add || op == BinaryOp::Subtract) {
        if (scalarLeft) {
          combined = op == BinaryOp::Add ? complexAdd(scalarValue, item) : complexSub(scalarValue, item);
        } else {
          combined = op == BinaryOp::Add ? complexAdd(item, scalarValue) : complexSub(item, scalarValue);
        }
      } else {
        error = CalcError::Unsupported;
        return false;
      }
      if (!complexToElement(combined, result->values()[i])) {
        error = CalcError::Domain;
        return false;
      }
    }
    error = CalcError::None;
    return true;
  }
  const ValueMatrix* matrix = workspace.matrixAt(container.payload.handle);
  if (matrix == nullptr) {
    error = CalcError::Domain;
    return false;
  }
  out = workspace.makeMatrixValue(matrix->rows, matrix->cols);
  if (out.kind == ValueKind::Invalid) {
    error = CalcError::TooComplex;
    return false;
  }
  ValueMatrix* result = workspace.matrixAt(out.payload.handle);
  for (int row = 0; row < matrix->rows; ++row) {
    for (int col = 0; col < matrix->cols; ++col) {
      ComplexNumber item{};
      if (!elementToComplex(matrix->values()[row * matrix->cols + col], item)) {
        error = CalcError::Domain;
        return false;
      }
      ComplexNumber combined{};
      if (op == BinaryOp::Multiply) {
        combined = complexMul(item, scalarValue);
      } else if (op == BinaryOp::Divide) {
        bool byZero = false;
        if (scalarLeft) {
          combined = complexDiv(scalarValue, item, byZero);
        } else {
          combined = complexDiv(item, scalarValue, byZero);
        }
        if (byZero) {
          error = CalcError::DivisionByZero;
          return false;
        }
      } else if (op == BinaryOp::Add || op == BinaryOp::Subtract) {
        if (scalarLeft) {
          combined = op == BinaryOp::Add ? complexAdd(scalarValue, item) : complexSub(scalarValue, item);
        } else {
          combined = op == BinaryOp::Add ? complexAdd(item, scalarValue) : complexSub(item, scalarValue);
        }
      } else {
        error = CalcError::Unsupported;
        return false;
      }
      if (!complexToElement(combined, result->values()[row * matrix->cols + col])) {
        error = CalcError::Domain;
        return false;
      }
    }
  }
  error = CalcError::None;
  return true;
}

bool matrixAddSub(const BinaryOp op, const ValueMatrix& a, const ValueMatrix& b, ValueWorkspace& workspace, Value& out,
                  CalcError& error) {
  if (!sameDimensions(a, b)) {
    error = CalcError::DimensionMismatch;
    return false;
  }
  out = workspace.makeMatrixValue(a.rows, a.cols);
  if (out.kind == ValueKind::Invalid) {
    error = CalcError::TooComplex;
    return false;
  }
  ValueMatrix* result = workspace.matrixAt(out.payload.handle);
  for (int row = 0; row < a.rows; ++row) {
    for (int col = 0; col < a.cols; ++col) {
      ComplexNumber x{};
      ComplexNumber y{};
      if (!elementToComplex(a.values()[row * a.cols + col], x) ||
          !elementToComplex(b.values()[row * a.cols + col], y)) {
        error = CalcError::Domain;
        return false;
      }
      const ComplexNumber value = op == BinaryOp::Add ? complexAdd(x, y) : complexSub(x, y);
      if (!complexToElement(value, result->values()[row * a.cols + col])) {
        error = CalcError::Domain;
        return false;
      }
    }
  }
  error = CalcError::None;
  return true;
}

bool matrixMultiply(const ValueMatrix& a, const ValueMatrix& b, ValueWorkspace& workspace, Value& out,
                    CalcError& error) {
  if (a.cols != b.rows) {
    error = CalcError::DimensionMismatch;
    return false;
  }
  out = workspace.makeMatrixValue(a.rows, b.cols);
  if (out.kind == ValueKind::Invalid) {
    error = CalcError::TooComplex;
    return false;
  }
  ValueMatrix* result = workspace.matrixAt(out.payload.handle);
  for (int row = 0; row < a.rows; ++row) {
    for (int col = 0; col < b.cols; ++col) {
      ComplexNumber sum{0.0, 0.0};
      for (int k = 0; k < a.cols; ++k) {
        ComplexNumber x{};
        ComplexNumber y{};
        if (!elementToComplex(a.values()[row * a.cols + k], x) || !elementToComplex(b.values()[k * b.cols + col], y)) {
          error = CalcError::Domain;
          return false;
        }
        sum = complexAdd(sum, complexMul(x, y));
      }
      if (!complexToElement(sum, result->values()[row * b.cols + col])) {
        error = CalcError::Domain;
        return false;
      }
    }
  }
  error = CalcError::None;
  return true;
}

bool listElementwise(const BinaryOp op, const ValueList& a, const ValueList& b, ValueWorkspace& workspace, Value& out,
                     CalcError& error) {
  if (op == BinaryOp::Add) {
    if (a.length + b.length > kMaxListLength) {
      error = CalcError::TooComplex;
      return false;
    }
    out = workspace.makeListValue(a.length + b.length);
    if (out.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    ValueList* result = workspace.listAt(out.payload.handle);
    for (int i = 0; i < a.length; ++i) result->values()[i] = a.values()[i];
    for (int i = 0; i < b.length; ++i) result->values()[a.length + i] = b.values()[i];
    error = CalcError::None;
    return true;
  }
  if (op == BinaryOp::Subtract) {
    if (a.length != b.length) {
      error = CalcError::DimensionMismatch;
      return false;
    }
    out = workspace.makeListValue(a.length);
    if (out.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    ValueList* result = workspace.listAt(out.payload.handle);
    for (int i = 0; i < a.length; ++i) {
      ComplexNumber x{};
      ComplexNumber y{};
      if (!elementToComplex(a.values()[i], x) || !elementToComplex(b.values()[i], y)) {
        error = CalcError::Domain;
        return false;
      }
      const ComplexNumber value = op == BinaryOp::Add ? complexAdd(x, y) : complexSub(x, y);
      if (!complexToElement(value, result->values()[i])) {
        error = CalcError::Domain;
        return false;
      }
    }
    error = CalcError::None;
    return true;
  }
  if (op == BinaryOp::Multiply && a.length == b.length) {
    out = workspace.makeListValue(a.length);
    if (out.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    ValueList* result = workspace.listAt(out.payload.handle);
    for (int i = 0; i < a.length; ++i) {
      ComplexNumber x{};
      ComplexNumber y{};
      if (!elementToComplex(a.values()[i], x) || !elementToComplex(b.values()[i], y)) {
        error = CalcError::Domain;
        return false;
      }
      if (!complexToElement(complexMul(x, y), result->values()[i])) {
        error = CalcError::Domain;
        return false;
      }
    }
    error = CalcError::None;
    return true;
  }
  error = CalcError::DimensionMismatch;
  return false;
}

struct VectorView {
  const ValueList* list = nullptr;
  const ValueMatrix* matrix = nullptr;
  int count = 0;

  bool get(const int index, ComplexNumber& out) const {
    if (list != nullptr) return elementToComplex(list->values()[index], out);
    if (matrix != nullptr) return elementToComplex(matrix->values()[index], out);
    return false;
  }
};

bool makeVectorView(const Value& value, ValueWorkspace& workspace, VectorView& view, CalcError& error) {
  if (value.kind == ValueKind::List) {
    view.list = workspace.listAt(value.payload.handle);
    if (view.list == nullptr) {
      error = CalcError::Domain;
      return false;
    }
    view.count = view.list->length;
    return true;
  }
  if (value.kind == ValueKind::Matrix) {
    view.matrix = workspace.matrixAt(value.payload.handle);
    if (view.matrix == nullptr) {
      error = CalcError::Domain;
      return false;
    }
    if (view.matrix->rows != 1 && view.matrix->cols != 1) {
      error = CalcError::DimensionMismatch;
      return false;
    }
    view.count = view.matrix->rows * view.matrix->cols;
    return true;
  }
  error = CalcError::DimensionMismatch;
  return false;
}

bool matrixDeterminant(const ValueMatrix& matrix, ComplexNumber& out, CalcError& error) {
  if (matrix.rows != matrix.cols) {
    error = CalcError::DimensionMismatch;
    return false;
  }
  const int n = matrix.rows;
  CalcArray<ComplexNumber> work;
  if (!work.allocate(static_cast<size_t>(n) * static_cast<size_t>(n))) {
    error = CalcError::TooComplex;
    return false;
  }
  const auto at = [&](const int row, const int col) -> ComplexNumber& { return work.data()[row * n + col]; };
  for (int row = 0; row < n; ++row) {
    for (int col = 0; col < n; ++col) {
      if (!elementToComplex(matrix.values()[row * n + col], at(row, col))) {
        error = CalcError::Domain;
        return false;
      }
    }
  }
  ComplexNumber det{1.0, 0.0};
  for (int col = 0; col < n; ++col) {
    int pivot = col;
    double best = complexAbs(at(col, col));
    for (int row = col + 1; row < n; ++row) {
      const double magnitude = complexAbs(at(row, col));
      if (magnitude > best) {
        best = magnitude;
        pivot = row;
      }
    }
    if (best <= 1e-12) {
      out = ComplexNumber{0.0, 0.0};
      error = CalcError::None;
      return true;
    }
    if (pivot != col) {
      for (int k = 0; k < n; ++k) complexSwap(at(col, k), at(pivot, k));
      det = complexNeg(det);
    }
    det = complexMul(det, at(col, col));
    bool divisionByZero = false;
    for (int row = col + 1; row < n; ++row) {
      const ComplexNumber factor = complexDiv(at(row, col), at(col, col), divisionByZero);
      if (divisionByZero) break;
      for (int k = col; k < n; ++k) {
        at(row, k) = complexSub(at(row, k), complexMul(factor, at(col, k)));
      }
    }
  }
  out = det;
  error = CalcError::None;
  return true;
}

bool matrixRref(const ValueMatrix& input, int* rankOut, ValueWorkspace* workspace, Value* out, CalcError& error) {
  const int rows = input.rows;
  const int cols = input.cols;
  CalcArray<ComplexNumber> work;
  if (!work.allocate(static_cast<size_t>(rows) * static_cast<size_t>(cols))) {
    error = CalcError::TooComplex;
    return false;
  }
  const auto at = [&](const int row, const int col) -> ComplexNumber& { return work.data()[row * cols + col]; };
  for (int row = 0; row < rows; ++row) {
    for (int col = 0; col < cols; ++col) {
      if (!elementToComplex(input.values()[row * cols + col], at(row, col))) {
        error = CalcError::Domain;
        return false;
      }
    }
  }
  int rank = 0;
  for (int col = 0; col < cols && rank < rows; ++col) {
    int pivot = rank;
    double best = complexAbs(at(rank, col));
    for (int row = rank + 1; row < rows; ++row) {
      const double magnitude = complexAbs(at(row, col));
      if (magnitude > best) {
        best = magnitude;
        pivot = row;
      }
    }
    if (best <= 1e-12) continue;
    if (pivot != rank) {
      for (int k = 0; k < cols; ++k) complexSwap(at(rank, k), at(pivot, k));
    }
    bool divisionByZero = false;
    const ComplexNumber pivotValue = at(rank, col);
    for (int k = 0; k < cols; ++k) at(rank, k) = complexDiv(at(rank, k), pivotValue, divisionByZero);
    for (int row = 0; row < rows; ++row) {
      if (row == rank) continue;
      const ComplexNumber factor = at(row, col);
      if (factor.real == 0.0 && factor.imag == 0.0) continue;
      for (int k = 0; k < cols; ++k) {
        at(row, k) = complexSub(at(row, k), complexMul(factor, at(rank, k)));
      }
    }
    ++rank;
  }
  if (rankOut != nullptr) *rankOut = rank;
  if (workspace != nullptr && out != nullptr) {
    Value result = workspace->makeMatrixValue(rows, cols);
    if (result.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    ValueMatrix* matrix = workspace->matrixAt(result.payload.handle);
    if (matrix == nullptr) {
      error = CalcError::TooComplex;
      return false;
    }
    for (int row = 0; row < rows; ++row) {
      for (int col = 0; col < cols; ++col) {
        if (!complexToElement(at(row, col), matrix->values()[row * cols + col])) {
          error = CalcError::Domain;
          return false;
        }
      }
    }
    *out = result;
  }
  error = CalcError::None;
  return true;
}

}  // namespace

bool collectionBinary(const BinaryOp op, const Value& left, const Value& right, ValueWorkspace& workspace, Value& out,
                      CalcError& error) {
  const bool leftList = left.kind == ValueKind::List;
  const bool rightList = right.kind == ValueKind::List;
  const bool leftMatrix = left.kind == ValueKind::Matrix;
  const bool rightMatrix = right.kind == ValueKind::Matrix;
  if (!leftList && !rightList && !leftMatrix && !rightMatrix) return false;

  if (op == BinaryOp::Power && leftMatrix && !rightList && !rightMatrix) {
    int64_t exponent = 0;
    bool ok = false;
    exponent = integerFromValue(right, ok);
    if (!ok) {
      error = CalcError::Domain;
      return true;
    }
    const bool result = matrixPower(left, exponent, workspace, out, error);
    return result || error != CalcError::None;
  }
  if (leftMatrix && rightMatrix) {
    if (op == BinaryOp::Add || op == BinaryOp::Subtract) {
      const ValueMatrix* a = workspace.matrixAt(left.payload.handle);
      const ValueMatrix* b = workspace.matrixAt(right.payload.handle);
      if (a == nullptr || b == nullptr) {
        error = CalcError::Domain;
        return true;
      }
      matrixAddSub(op, *a, *b, workspace, out, error);
      return true;
    }
    if (op == BinaryOp::Multiply) {
      const ValueMatrix* a = workspace.matrixAt(left.payload.handle);
      const ValueMatrix* b = workspace.matrixAt(right.payload.handle);
      if (a == nullptr || b == nullptr) {
        error = CalcError::Domain;
        return true;
      }
      matrixMultiply(*a, *b, workspace, out, error);
      return true;
    }
    error = CalcError::Unsupported;
    return true;
  }
  if (leftList && rightList) {
    if (op == BinaryOp::Add || op == BinaryOp::Subtract || op == BinaryOp::Multiply) {
      const ValueList* a = workspace.listAt(left.payload.handle);
      const ValueList* b = workspace.listAt(right.payload.handle);
      if (a == nullptr || b == nullptr) {
        error = CalcError::Domain;
        return true;
      }
      listElementwise(op, *a, *b, workspace, out, error);
      return true;
    }
    error = CalcError::Unsupported;
    return true;
  }
  if (leftList || leftMatrix || rightList || rightMatrix) {
    const Value& container = (leftList || leftMatrix) ? left : right;
    const Value& scalar = (leftList || leftMatrix) ? right : left;
    if (scalar.kind == ValueKind::List || scalar.kind == ValueKind::Matrix) {
      error = CalcError::DimensionMismatch;
      return true;
    }
    if (op == BinaryOp::Add || op == BinaryOp::Subtract || op == BinaryOp::Multiply || op == BinaryOp::Divide) {
      listOrMatrixScalarBinary(op, container, scalar, !(leftList || leftMatrix), workspace, out, error);
      return true;
    }
    error = CalcError::Unsupported;
    return true;
  }
  return false;
}

bool matrixPower(const Value& base, const int64_t exponent, ValueWorkspace& workspace, Value& out, CalcError& error) {
  if (base.kind != ValueKind::Matrix) {
    error = CalcError::Domain;
    return false;
  }
  const ValueMatrix* matrix = workspace.matrixAt(base.payload.handle);
  if (matrix == nullptr || matrix->rows != matrix->cols) {
    error = CalcError::DimensionMismatch;
    return false;
  }
  if (exponent < 0) {
    Value inverse;
    if (!matrixBuiltin(FunctionId::Inv, &base, 1, workspace, inverse, error)) return false;
    return matrixPower(inverse, -exponent, workspace, out, error);
  }
  Value result;
  if (exponent == 0) {
    Value arg = Value::rational(RationalNumber{matrix->rows, 1});
    return matrixBuiltin(FunctionId::Identity, &arg, 1, workspace, out, error);
  }
  // Allocate identity into the result then multiply iteratively.
  Value current = base;
  bool first = true;
  int64_t power = exponent;
  Value accumulator;
  while (power > 0) {
    if ((power & 1) != 0) {
      if (first) {
        accumulator = current;
        first = false;
      } else {
        const ValueMatrix* a = workspace.matrixAt(accumulator.payload.handle);
        const ValueMatrix* b = workspace.matrixAt(current.payload.handle);
        if (a == nullptr || b == nullptr) {
          error = CalcError::Domain;
          return false;
        }
        Value product;
        if (!matrixMultiply(*a, *b, workspace, product, error)) return false;
        accumulator = product;
      }
    }
    power >>= 1;
    if (power > 0) {
      const ValueMatrix* a = workspace.matrixAt(current.payload.handle);
      if (a == nullptr) {
        error = CalcError::Domain;
        return false;
      }
      Value squared;
      if (!matrixMultiply(*a, *a, workspace, squared, error)) return false;
      current = squared;
    }
  }
  out = accumulator;
  error = CalcError::None;
  return true;
}

bool matrixBuiltin(const FunctionId id, const Value* args, const int argc, ValueWorkspace& workspace, Value& out,
                   CalcError& error) {
  error = CalcError::None;
  if (id == FunctionId::Identity) {
    if (argc < 1) {
      error = CalcError::ArgumentCount;
      return false;
    }
    int64_t n = 0;
    bool ok = false;
    n = integerFromValue(args[0], ok);
    if (!ok || n < 1 || n > kMaxMatrixDim) {
      error = CalcError::Domain;
      return false;
    }
    int cols = static_cast<int>(n);
    if (argc >= 2) {
      int64_t m = 0;
      m = integerFromValue(args[1], ok);
      if (!ok || m < 1 || m > kMaxMatrixDim) {
        error = CalcError::Domain;
        return false;
      }
      cols = static_cast<int>(m);
    }
    const int rows = static_cast<int>(n);
    out = workspace.makeMatrixValue(rows, cols);
    if (out.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    ValueMatrix* matrix = workspace.matrixAt(out.payload.handle);
    for (int row = 0; row < rows; ++row) {
      for (int col = 0; col < cols; ++col) {
        matrix->values()[row * cols + col] = Value::rational(RationalNumber{row == col ? 1 : 0, 1});
      }
    }
    return true;
  }
  if (argc < 1) {
    error = CalcError::ArgumentCount;
    return false;
  }
  if (id == FunctionId::Dim || id == FunctionId::Rows || id == FunctionId::Cols) {
    if (args[0].kind == ValueKind::Matrix) {
      const ValueMatrix* matrix = workspace.matrixAt(args[0].payload.handle);
      if (matrix == nullptr) {
        error = CalcError::Domain;
        return false;
      }
      if (id == FunctionId::Rows) {
        out = Value::rational(RationalNumber{matrix->rows, 1});
        return true;
      }
      if (id == FunctionId::Cols) {
        out = Value::rational(RationalNumber{matrix->cols, 1});
        return true;
      }
      out = workspace.makeListValue(2);
      if (out.kind == ValueKind::Invalid) {
        error = CalcError::TooComplex;
        return false;
      }
      ValueList* list = workspace.listAt(out.payload.handle);
      list->values()[0] = Value::rational(RationalNumber{matrix->rows, 1});
      list->values()[1] = Value::rational(RationalNumber{matrix->cols, 1});
      return true;
    }
    if (args[0].kind == ValueKind::List) {
      const ValueList* list = workspace.listAt(args[0].payload.handle);
      if (list == nullptr) {
        error = CalcError::Domain;
        return false;
      }
      if (id == FunctionId::Rows) {
        out = Value::rational(RationalNumber{1, 1});
        return true;
      }
      if (id == FunctionId::Cols) {
        out = Value::rational(RationalNumber{list->length, 1});
        return true;
      }
      out = workspace.makeListValue(2);
      if (out.kind == ValueKind::Invalid) {
        error = CalcError::TooComplex;
        return false;
      }
      ValueList* dims = workspace.listAt(out.payload.handle);
      dims->values()[0] = Value::rational(RationalNumber{1, 1});
      dims->values()[1] = Value::rational(RationalNumber{list->length, 1});
      return true;
    }
    error = CalcError::DimensionMismatch;
    return false;
  }
  if (id == FunctionId::Dot || id == FunctionId::Cross) {
    if (argc != 2) {
      error = CalcError::ArgumentCount;
      return false;
    }
    VectorView left;
    VectorView right;
    if (!makeVectorView(args[0], workspace, left, error) || !makeVectorView(args[1], workspace, right, error)) {
      return false;
    }
    if (id == FunctionId::Dot) {
      if (left.count != right.count) {
        error = CalcError::DimensionMismatch;
        return false;
      }
      ComplexNumber sum{0.0, 0.0};
      for (int i = 0; i < left.count; ++i) {
        ComplexNumber a{};
        ComplexNumber b{};
        if (!left.get(i, a) || !right.get(i, b)) {
          error = CalcError::Domain;
          return false;
        }
        sum = complexAdd(sum, complexMul(a, b));
      }
      return complexToElement(sum, out);
    }
    if (left.count != 3 || right.count != 3) {
      error = CalcError::DimensionMismatch;
      return false;
    }
    ComplexNumber l[3] = {};
    ComplexNumber r[3] = {};
    for (int i = 0; i < 3; ++i) {
      if (!left.get(i, l[i]) || !right.get(i, r[i])) {
        error = CalcError::Domain;
        return false;
      }
    }
    const ComplexNumber x = complexSub(complexMul(l[1], r[2]), complexMul(l[2], r[1]));
    const ComplexNumber y = complexSub(complexMul(l[2], r[0]), complexMul(l[0], r[2]));
    const ComplexNumber z = complexSub(complexMul(l[0], r[1]), complexMul(l[1], r[0]));
    out = workspace.makeListValue(3);
    if (out.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    ValueList* list = workspace.listAt(out.payload.handle);
    if (!complexToElement(x, list->values()[0]) || !complexToElement(y, list->values()[1]) ||
        !complexToElement(z, list->values()[2])) {
      error = CalcError::Domain;
      return false;
    }
    return true;
  }
  if (args[0].kind != ValueKind::Matrix) {
    if (id == FunctionId::Det || id == FunctionId::Inv || id == FunctionId::Transpose || id == FunctionId::Trace ||
        id == FunctionId::Rank || id == FunctionId::Rref) {
      error = CalcError::DimensionMismatch;
      return false;
    }
    if (id == FunctionId::Norm) {
      VectorView vector;
      if (!makeVectorView(args[0], workspace, vector, error)) return false;
      double p = 2.0;
      if (argc >= 2) {
        int64_t pInt = 0;
        bool ok = false;
        pInt = integerFromValue(args[1], ok);
        if (ok && pInt > 0) p = static_cast<double>(pInt);
      }
      double sum = 0.0;
      for (int i = 0; i < vector.count; ++i) {
        ComplexNumber item{};
        if (!vector.get(i, item)) {
          error = CalcError::Domain;
          return false;
        }
        sum += std::pow(complexAbs(item), p);
      }
      out = Value::real(std::pow(sum, 1.0 / p));
      return true;
    }
    error = CalcError::DimensionMismatch;
    return false;
  }
  const ValueMatrix* matrix = workspace.matrixAt(args[0].payload.handle);
  if (matrix == nullptr) {
    error = CalcError::Domain;
    return false;
  }
  switch (id) {
    case FunctionId::Det: {
      ComplexNumber det{};
      if (!matrixDeterminant(*matrix, det, error)) return false;
      return complexToElement(det, out);
    }
    case FunctionId::Inv:
      return invertOrSolve(*matrix, true, nullptr, workspace, out, error);
    case FunctionId::Transpose: {
      out = workspace.makeMatrixValue(matrix->cols, matrix->rows);
      if (out.kind == ValueKind::Invalid) {
        error = CalcError::TooComplex;
        return false;
      }
      ValueMatrix* result = workspace.matrixAt(out.payload.handle);
      for (int row = 0; row < matrix->rows; ++row) {
        for (int col = 0; col < matrix->cols; ++col) {
          result->values()[col * matrix->rows + row] = matrix->values()[row * matrix->cols + col];
        }
      }
      return true;
    }
    case FunctionId::Trace: {
      if (matrix->rows != matrix->cols) {
        error = CalcError::DimensionMismatch;
        return false;
      }
      ComplexNumber sum{0.0, 0.0};
      for (int i = 0; i < matrix->rows; ++i) {
        ComplexNumber value{};
        if (!elementToComplex(matrix->values()[i * matrix->cols + i], value)) {
          error = CalcError::Domain;
          return false;
        }
        sum = complexAdd(sum, value);
      }
      return complexToElement(sum, out);
    }
    case FunctionId::Rank: {
      int rank = 0;
      if (!matrixRref(*matrix, &rank, nullptr, nullptr, error)) return false;
      out = Value::rational(RationalNumber{rank, 1});
      return true;
    }
    case FunctionId::Rref:
      return matrixRref(*matrix, nullptr, &workspace, &out, error);
    case FunctionId::Norm: {
      double sum = 0.0;
      for (int i = 0; i < matrix->rows * matrix->cols; ++i) {
        ComplexNumber value{};
        if (!elementToComplex(matrix->values()[i], value)) {
          error = CalcError::Domain;
          return false;
        }
        const double magnitude = complexAbs(value);
        sum += magnitude * magnitude;
      }
      out = Value::real(std::sqrt(sum));
      return true;
    }
    default:
      break;
  }
  error = CalcError::Unsupported;
  return false;
}

bool matrixSolveLinear(const Value& matrixValue, const Value& rhsValue, ValueWorkspace& workspace, Value& out,
                       CalcError& error) {
  if (matrixValue.kind == ValueKind::Matrix && rhsValue.kind == ValueKind::Matrix) {
    const ValueMatrix* matrix = workspace.matrixAt(matrixValue.payload.handle);
    const ValueMatrix* rhs = workspace.matrixAt(rhsValue.payload.handle);
    if (matrix == nullptr || rhs == nullptr) {
      error = CalcError::Domain;
      return false;
    }
    return invertOrSolve(*matrix, false, rhs, workspace, out, error);
  }
  if (matrixValue.kind == ValueKind::Matrix && rhsValue.kind == ValueKind::List) {
    const ValueMatrix* matrix = workspace.matrixAt(matrixValue.payload.handle);
    const ValueList* rhsList = workspace.listAt(rhsValue.payload.handle);
    if (matrix == nullptr || rhsList == nullptr || matrix->rows != rhsList->length) {
      error = CalcError::DimensionMismatch;
      return false;
    }
    Value rhsMatrix = workspace.makeMatrixValue(rhsList->length, 1);
    if (rhsMatrix.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    ValueMatrix* rhsData = workspace.matrixAt(rhsMatrix.payload.handle);
    for (int i = 0; i < rhsList->length; ++i) rhsData->values()[i] = rhsList->values()[i];
    Value solutionMatrix;
    if (!invertOrSolve(*matrix, false, rhsData, workspace, solutionMatrix, error)) return false;
    const ValueMatrix* solution = workspace.matrixAt(solutionMatrix.payload.handle);
    out = workspace.makeListValue(solution->rows);
    if (out.kind == ValueKind::Invalid) {
      error = CalcError::TooComplex;
      return false;
    }
    ValueList* solutionList = workspace.listAt(out.payload.handle);
    for (int i = 0; i < solution->rows; ++i) solutionList->values()[i] = solution->values()[i];
    return true;
  }
  error = CalcError::DimensionMismatch;
  return false;
}

}  // namespace calc
