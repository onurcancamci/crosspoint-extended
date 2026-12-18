#pragma once

#include <cstdint>
#include <utility>

#include "CalcAlloc.h"
#include "CalcCas.h"
#include "CalcValue.h"

namespace calc {

// TI-84-level capacities; list/matrix value storage is allocated per live slot.
constexpr int kMaxListLength = 999;
constexpr int kMaxMatrixDim = 99;
constexpr int kMaxListSlots = 16;
constexpr int kMaxMatrixSlots = 10;

struct ValueList {
  int length = 0;

  ValueList() = default;
  ValueList(ValueList&&) noexcept = default;
  ValueList& operator=(ValueList&&) noexcept = default;
  ValueList(const ValueList&) = delete;
  ValueList& operator=(const ValueList&) = delete;

  Value* values() { return storage.data(); }
  const Value* values() const { return storage.data(); }

 private:
  friend struct ValueWorkspace;
  CalcArray<Value> storage;
};

struct ValueMatrix {
  int rows = 0;
  int cols = 0;

  ValueMatrix() = default;
  ValueMatrix(ValueMatrix&&) noexcept = default;
  ValueMatrix& operator=(ValueMatrix&&) noexcept = default;
  ValueMatrix(const ValueMatrix&) = delete;
  ValueMatrix& operator=(const ValueMatrix&) = delete;

  Value* values() { return storage.data(); }
  const Value* values() const { return storage.data(); }

 private:
  friend struct ValueWorkspace;
  CalcArray<Value> storage;
};

struct ValueText {
  char text[kMaxTextLength + 1] = {};
};

// Caller-owned arena for list/matrix values. Live slots allocate their element
// buffers on demand; scalar stack frames stay small and memory caps are explicit.
struct ValueWorkspace {
  ValueList lists[kMaxListSlots];
  ValueMatrix matrices[kMaxMatrixSlots];
  UnitQuantity units[kMaxUnitSlots];
  ValueText texts[kMaxTextSlots];
  CasWorkspace cas;
  int listCount = 0;
  int matrixCount = 0;
  int unitCount = 0;
  int textCount = 0;

  void reset() {
    for (int i = 0; i < kMaxListSlots; ++i) lists[i] = ValueList{};
    for (int i = 0; i < kMaxMatrixSlots; ++i) matrices[i] = ValueMatrix{};
    listCount = 0;
    matrixCount = 0;
    unitCount = 0;
    textCount = 0;
    cas.reset();
  }

  int allocateList(int length);
  int allocateMatrix(int rows, int cols);
  ValueList* listAt(uint16_t slot);
  const ValueList* listAt(uint16_t slot) const;
  ValueMatrix* matrixAt(uint16_t slot);
  const ValueMatrix* matrixAt(uint16_t slot) const;
  Value makeListValue(int length);
  Value makeMatrixValue(int rows, int cols);
  int allocateUnit(const UnitQuantity& unit);
  UnitQuantity* unitAt(uint16_t slot);
  const UnitQuantity* unitAt(uint16_t slot) const;
  Value makeUnitValue(const UnitQuantity& unit);
  int allocateText(const char* text);
  const ValueText* textAt(uint16_t slot) const;
  Value makeTextValue(const char* text);
};

}  // namespace calc
