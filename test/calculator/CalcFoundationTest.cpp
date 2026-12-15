#include <gtest/gtest.h>

#include <cstring>
#include <limits>

#include "CalcArena.h"
#include "CalcValue.h"

namespace {

TEST(CalcValueFoundation, NumberFormats) {
  char out[48];
  calc::NumberFormatSettings settings;
  settings.mode = calc::NumberFormatMode::Fixed;
  settings.decimalPlaces = 3;
  ASSERT_GT(calc::formatNumber(12.3456, out, sizeof(out), settings), 0);
  EXPECT_STREQ(out, "12.346");

  settings.mode = calc::NumberFormatMode::Scientific;
  settings.significantDigits = 4;
  ASSERT_GT(calc::formatNumber(1234.6, out, sizeof(out), settings), 0);
  EXPECT_STREQ(out, "1.235e+03");

  settings.mode = calc::NumberFormatMode::Engineering;
  settings.significantDigits = 4;
  ASSERT_GT(calc::formatNumber(12345.0, out, sizeof(out), settings), 0);
  EXPECT_STREQ(out, "12.35e+03");

  ASSERT_GT(calc::formatNumber(0.0123, out, sizeof(out), settings), 0);
  EXPECT_STREQ(out, "12.30e-03");

  settings.mode = calc::NumberFormatMode::Auto;
  settings.significantDigits = 12;
  ASSERT_GT(calc::formatNumber(41.2806487525, out, sizeof(out), settings), 0);
  EXPECT_STREQ(out, "41.2806487525");
  ASSERT_GT(calc::formatNumber(-0.0, out, sizeof(out), settings), 0);
  EXPECT_STREQ(out, "0");
}

TEST(CalcValueFoundation, ValueKindsAndRationalNormalization) {
  const calc::Value real = calc::Value::real(1.5);
  EXPECT_EQ(real.kind, calc::ValueKind::Real);
  EXPECT_DOUBLE_EQ(real.payload.real, 1.5);

  const calc::Value complex = calc::Value::complex(calc::ComplexNumber{2.0, -3.0});
  EXPECT_EQ(complex.kind, calc::ValueKind::Complex);
  EXPECT_DOUBLE_EQ(complex.payload.complex.real, 2.0);
  EXPECT_DOUBLE_EQ(complex.payload.complex.imag, -3.0);

  bool overflow = false;
  calc::RationalNumber r = calc::normalizeRational(6, -8, overflow);
  EXPECT_FALSE(overflow);
  EXPECT_EQ(r.numerator, -3);
  EXPECT_EQ(r.denominator, 4);
  r = calc::normalizeRational(0, -5, overflow);
  EXPECT_FALSE(overflow);
  EXPECT_EQ(r.numerator, 0);
  EXPECT_EQ(r.denominator, 1);
  r = calc::normalizeRational(1, 0, overflow);
  EXPECT_TRUE(overflow);
  r = calc::normalizeRational(std::numeric_limits<int64_t>::min(), 1, overflow);
  EXPECT_TRUE(overflow);
}

TEST(CalcArenaFoundation, AllocatesAndBoundsListsAndMatrices) {
  static calc::ValueWorkspace workspace;
  workspace.reset();
  EXPECT_EQ(workspace.makeListValue(3).kind, calc::ValueKind::List);
  EXPECT_NE(workspace.listAt(0), nullptr);
  EXPECT_EQ(workspace.listAt(0)->length, 3);
  EXPECT_EQ(workspace.listAt(1), nullptr);
  EXPECT_EQ(workspace.allocateList(-1), -1);
  EXPECT_EQ(workspace.allocateList(calc::kMaxListLength + 1), -1);
  for (int i = 1; i < calc::kMaxListSlots; ++i) EXPECT_GE(workspace.allocateList(1), 0);
  EXPECT_EQ(workspace.allocateList(1), -1);

  EXPECT_EQ(workspace.makeMatrixValue(2, 3).kind, calc::ValueKind::Matrix);
  ASSERT_NE(workspace.matrixAt(0), nullptr);
  EXPECT_EQ(workspace.matrixAt(0)->rows, 2);
  EXPECT_EQ(workspace.matrixAt(0)->cols, 3);
  EXPECT_EQ(workspace.allocateMatrix(0, 2), -1);
  EXPECT_EQ(workspace.allocateMatrix(calc::kMaxMatrixDim + 1, 1), -1);
  for (int i = 1; i < calc::kMaxMatrixSlots; ++i) EXPECT_GE(workspace.allocateMatrix(1, 1), 0);
  EXPECT_EQ(workspace.allocateMatrix(1, 1), -1);
  workspace.reset();
  EXPECT_EQ(workspace.listAt(0), nullptr);
  EXPECT_EQ(workspace.matrixAt(0), nullptr);

  // Maximum capacities allocate on demand and release cleanly.
  EXPECT_EQ(workspace.makeListValue(calc::kMaxListLength).kind, calc::ValueKind::List);
  ASSERT_NE(workspace.listAt(0), nullptr);
  EXPECT_EQ(workspace.listAt(0)->length, calc::kMaxListLength);
  ASSERT_NE(workspace.listAt(0)->values(), nullptr);
  EXPECT_EQ(workspace.makeMatrixValue(calc::kMaxMatrixDim, calc::kMaxMatrixDim).kind, calc::ValueKind::Matrix);
  ASSERT_NE(workspace.matrixAt(0), nullptr);
  EXPECT_EQ(workspace.matrixAt(0)->rows, calc::kMaxMatrixDim);
  EXPECT_EQ(workspace.matrixAt(0)->cols, calc::kMaxMatrixDim);
  ASSERT_NE(workspace.matrixAt(0)->values(), nullptr);
  workspace.reset();
  EXPECT_EQ(workspace.listAt(0), nullptr);
  EXPECT_EQ(workspace.matrixAt(0), nullptr);
}

}  // namespace
