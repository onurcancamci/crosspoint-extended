#pragma once

#include <cstdint>

#include "CalcValue.h"

namespace calc {

struct UnitDef {
  const char* symbol;
  int8_t dims[kUnitDimensionCount];
  double scale;
  double offset;
};

// Prefix is optional; the returned unit id is 1-based for display metadata.
bool unitFromName(const char* name, int length, UnitDef& out, uint16_t& unitId);
const UnitDef* unitById(uint16_t unitId);
const char* unitSymbol(uint16_t unitId);
bool unitDimsCompatible(const int8_t* left, const int8_t* right);
UnitQuantity makeUnitQuantity(double siValue, const UnitDef& def, uint16_t unitId);
UnitQuantity unitMultiply(const UnitQuantity& left, const UnitQuantity& right);
UnitQuantity unitDivide(const UnitQuantity& left, const UnitQuantity& right, bool& divisionByZero);
void unitCombineDims(const int8_t* left, const int8_t* right, int8_t* out, int sign);
double unitToSI(double value, const UnitDef& def);
double unitFromSI(double siValue, const UnitDef& def);
int formatUnitDims(const int8_t* dims, char* out, size_t size);
int formatUnitValue(const UnitQuantity& quantity, const NumberFormatSettings& settings, char* out, size_t size);

struct PhysicalConstant {
  const char* name;
  double siValue;
  int8_t dims[kUnitDimensionCount];
  const char* numSymbol;
  const char* denSymbol;
  double displayScale;
};

bool lookupPhysicalConstant(const char* name, int length, PhysicalConstant& out);
UnitQuantity makeConstantQuantity(const PhysicalConstant& constant);

}  // namespace calc
