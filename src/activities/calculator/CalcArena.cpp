#include "CalcArena.h"

#include <cstring>

namespace calc {

int ValueWorkspace::allocateList(const int length) {
  if (length < 0 || length > kMaxListLength || listCount >= kMaxListSlots) return -1;
  ValueList& slot = lists[listCount];
  if (!slot.storage.allocate(static_cast<size_t>(length))) return -1;
  slot.length = length;
  return listCount++;
}

int ValueWorkspace::allocateMatrix(const int rows, const int cols) {
  if (rows < 1 || rows > kMaxMatrixDim || cols < 1 || cols > kMaxMatrixDim || matrixCount >= kMaxMatrixSlots) {
    return -1;
  }
  ValueMatrix& slot = matrices[matrixCount];
  if (!slot.storage.allocate(static_cast<size_t>(rows) * static_cast<size_t>(cols))) return -1;
  slot.rows = rows;
  slot.cols = cols;
  return matrixCount++;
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

int ValueWorkspace::allocateUnit(const UnitQuantity& unit) {
  if (unitCount >= kMaxUnitSlots) return -1;
  const int slot = unitCount++;
  units[slot] = unit;
  return slot;
}

UnitQuantity* ValueWorkspace::unitAt(const uint16_t slot) {
  if (slot >= static_cast<uint16_t>(unitCount)) return nullptr;
  return &units[slot];
}

const UnitQuantity* ValueWorkspace::unitAt(const uint16_t slot) const {
  if (slot >= static_cast<uint16_t>(unitCount)) return nullptr;
  return &units[slot];
}

Value ValueWorkspace::makeUnitValue(const UnitQuantity& unit) {
  const int slot = allocateUnit(unit);
  if (slot < 0) return Value{};
  return Value::handle(ValueKind::Unit, static_cast<uint16_t>(slot));
}

int ValueWorkspace::allocateText(const char* text) {
  if (text == nullptr || textCount >= kMaxTextSlots) return -1;
  const int slot = textCount++;
  texts[slot] = ValueText{};
  size_t length = 0;
  while (length < kMaxTextLength && text[length] != '\0') ++length;
  std::memcpy(texts[slot].text, text, length);
  texts[slot].text[length] = '\0';
  return slot;
}

const ValueText* ValueWorkspace::textAt(const uint16_t slot) const {
  if (slot >= static_cast<uint16_t>(textCount)) return nullptr;
  return &texts[slot];
}

Value ValueWorkspace::makeTextValue(const char* text) {
  const int slot = allocateText(text);
  if (slot < 0) return Value{};
  return Value::handle(ValueKind::Text, static_cast<uint16_t>(slot));
}

}  // namespace calc
