#include "CalcArena.h"

namespace calc {

int ValueWorkspace::allocateList(const int length) {
  if (length < 0 || length > kMaxListLength || listCount >= kMaxListSlots) return -1;
  const int slot = listCount++;
  lists[slot].length = length;
  for (int i = 0; i < length; ++i) lists[slot].values[i] = Value{};
  return slot;
}

int ValueWorkspace::allocateMatrix(const int rows, const int cols) {
  if (rows < 1 || rows > kMaxMatrixDim || cols < 1 || cols > kMaxMatrixDim || matrixCount >= kMaxMatrixSlots) {
    return -1;
  }
  const int slot = matrixCount++;
  matrices[slot].rows = rows;
  matrices[slot].cols = cols;
  const int total = rows * cols;
  for (int i = 0; i < total; ++i) matrices[slot].values[i] = Value{};
  return slot;
}

ValueList* ValueWorkspace::listAt(const uint16_t slot) {
  if (slot >= static_cast<uint16_t>(listCount)) return nullptr;
  return &lists[slot];
}

const ValueList* ValueWorkspace::listAt(const uint16_t slot) const {
  if (slot >= static_cast<uint16_t>(listCount)) return nullptr;
  return &lists[slot];
}

ValueMatrix* ValueWorkspace::matrixAt(const uint16_t slot) {
  if (slot >= static_cast<uint16_t>(matrixCount)) return nullptr;
  return &matrices[slot];
}

const ValueMatrix* ValueWorkspace::matrixAt(const uint16_t slot) const {
  if (slot >= static_cast<uint16_t>(matrixCount)) return nullptr;
  return &matrices[slot];
}

Value ValueWorkspace::makeListValue(const int length) {
  const int slot = allocateList(length);
  if (slot < 0) return Value{};
  return Value::handle(ValueKind::List, static_cast<uint16_t>(slot));
}

Value ValueWorkspace::makeMatrixValue(const int rows, const int cols) {
  const int slot = allocateMatrix(rows, cols);
  if (slot < 0) return Value{};
  return Value::handle(ValueKind::Matrix, static_cast<uint16_t>(slot));
}

}  // namespace calc
