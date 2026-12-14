#pragma once

#include <cstdint>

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

// Caller-owned fixed arena for list/matrix values. Lives in the calculator
// workspace so scalar stack frames stay small and memory caps are explicit.
struct ValueWorkspace {
  ValueList lists[kMaxListSlots];
  ValueMatrix matrices[kMaxMatrixSlots];
  int listCount = 0;
  int matrixCount = 0;

  void reset() {
    listCount = 0;
    matrixCount = 0;
  }

  int allocateList(int length);
  int allocateMatrix(int rows, int cols);
  ValueList* listAt(uint16_t slot);
  const ValueList* listAt(uint16_t slot) const;
  ValueMatrix* matrixAt(uint16_t slot);
  const ValueMatrix* matrixAt(uint16_t slot) const;
  Value makeListValue(int length);
  Value makeMatrixValue(int rows, int cols);
};

}  // namespace calc
