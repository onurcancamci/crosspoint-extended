#pragma once

#include <cstdint>

#include "CalcCas.h"
#include "CalcValue.h"

namespace calc {

constexpr int kMaxListLength = 128;
constexpr int kMaxMatrixDim = 8;
constexpr int kMaxListSlots = 4;
constexpr int kMaxMatrixSlots = 4;

struct ValueList {
  int length = 0;
  Value values[kMaxListLength];
};

struct ValueMatrix {
  int rows = 0;
  int cols = 0;
  Value values[kMaxMatrixDim * kMaxMatrixDim];
};

struct ValueText {
  char text[kMaxTextLength + 1] = {};
};

// Caller-owned fixed arena for list/matrix values. Lives in the calculator
// workspace so scalar stack frames stay small and memory caps are explicit.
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
