#include "CalcUnit.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace calc {
namespace {

constexpr int L = 0;
constexpr int M = 1;
constexpr int T = 2;
constexpr int I = 3;
constexpr int K = 4;
constexpr int N = 5;
constexpr int J = 6;

#define DIMS(a, b, c, d, e, f, g) {a, b, c, d, e, f, g}

constexpr UnitDef kUnits[] = {
    {"m", DIMS(1, 0, 0, 0, 0, 0, 0), 1.0, 0.0},
    {"km", DIMS(1, 0, 0, 0, 0, 0, 0), 1000.0, 0.0},
    {"cm", DIMS(1, 0, 0, 0, 0, 0, 0), 0.01, 0.0},
    {"mm", DIMS(1, 0, 0, 0, 0, 0, 0), 0.001, 0.0},
    {"um", DIMS(1, 0, 0, 0, 0, 0, 0), 1e-6, 0.0},
    {"nm", DIMS(1, 0, 0, 0, 0, 0, 0), 1e-9, 0.0},
    {"in", DIMS(1, 0, 0, 0, 0, 0, 0), 0.0254, 0.0},
    {"ft", DIMS(1, 0, 0, 0, 0, 0, 0), 0.3048, 0.0},
    {"yd", DIMS(1, 0, 0, 0, 0, 0, 0), 0.9144, 0.0},
    {"mi", DIMS(1, 0, 0, 0, 0, 0, 0), 1609.344, 0.0},
    {"kg", DIMS(0, 1, 0, 0, 0, 0, 0), 1.0, 0.0},
    {"g", DIMS(0, 1, 0, 0, 0, 0, 0), 0.001, 0.0},
    {"gram", DIMS(0, 1, 0, 0, 0, 0, 0), 0.001, 0.0},
    {"mg", DIMS(0, 1, 0, 0, 0, 0, 0), 1e-6, 0.0},
    {"lb", DIMS(0, 1, 0, 0, 0, 0, 0), 0.45359237, 0.0},
    {"oz", DIMS(0, 1, 0, 0, 0, 0, 0), 0.028349523125, 0.0},
    {"s", DIMS(0, 0, 1, 0, 0, 0, 0), 1.0, 0.0},
    {"ms", DIMS(0, 0, 1, 0, 0, 0, 0), 0.001, 0.0},
    {"us", DIMS(0, 0, 1, 0, 0, 0, 0), 1e-6, 0.0},
    {"ns", DIMS(0, 0, 1, 0, 0, 0, 0), 1e-9, 0.0},
    {"min", DIMS(0, 0, 1, 0, 0, 0, 0), 60.0, 0.0},
    {"h", DIMS(0, 0, 1, 0, 0, 0, 0), 3600.0, 0.0},
    {"hr", DIMS(0, 0, 1, 0, 0, 0, 0), 3600.0, 0.0},
    {"day", DIMS(0, 0, 1, 0, 0, 0, 0), 86400.0, 0.0},
    {"A", DIMS(0, 0, 0, 1, 0, 0, 0), 1.0, 0.0},
    {"mA", DIMS(0, 0, 0, 1, 0, 0, 0), 0.001, 0.0},
    {"K", DIMS(0, 0, 0, 0, 1, 0, 0), 1.0, 0.0},
    {"degC", DIMS(0, 0, 0, 0, 1, 0, 0), 1.0, 273.15},
    {"\xC2\xB0"
     "C",
     DIMS(0, 0, 0, 0, 1, 0, 0), 1.0, 273.15},
    {"degF", DIMS(0, 0, 0, 0, 1, 0, 0), 5.0 / 9.0, 255.3722222222222},
    {"\xC2\xB0"
     "F",
     DIMS(0, 0, 0, 0, 1, 0, 0), 5.0 / 9.0, 255.3722222222222},
    {"mol", DIMS(0, 0, 0, 0, 0, 1, 0), 1.0, 0.0},
    {"mmol", DIMS(0, 0, 0, 0, 0, 1, 0), 0.001, 0.0},
    {"cd", DIMS(0, 0, 0, 0, 0, 0, 1), 1.0, 0.0},
    {"Hz", DIMS(0, 0, -1, 0, 0, 0, 0), 1.0, 0.0},
    {"kHz", DIMS(0, 0, -1, 0, 0, 0, 0), 1000.0, 0.0},
    {"MHz", DIMS(0, 0, -1, 0, 0, 0, 0), 1e6, 0.0},
    {"GHz", DIMS(0, 0, -1, 0, 0, 0, 0), 1e9, 0.0},
    {"N", DIMS(1, 1, -2, 0, 0, 0, 0), 1.0, 0.0},
    {"kN", DIMS(1, 1, -2, 0, 0, 0, 0), 1000.0, 0.0},
    {"J", DIMS(2, 1, -2, 0, 0, 0, 0), 1.0, 0.0},
    {"kJ", DIMS(2, 1, -2, 0, 0, 0, 0), 1000.0, 0.0},
    {"cal", DIMS(2, 1, -2, 0, 0, 0, 0), 4.184, 0.0},
    {"kcal", DIMS(2, 1, -2, 0, 0, 0, 0), 4184.0, 0.0},
    {"W", DIMS(2, 1, -3, 0, 0, 0, 0), 1.0, 0.0},
    {"kW", DIMS(2, 1, -3, 0, 0, 0, 0), 1000.0, 0.0},
    {"MW", DIMS(2, 1, -3, 0, 0, 0, 0), 1e6, 0.0},
    {"hp", DIMS(2, 1, -3, 0, 0, 0, 0), 745.6998715822702, 0.0},
    {"Pa", DIMS(-1, 1, -2, 0, 0, 0, 0), 1.0, 0.0},
    {"kPa", DIMS(-1, 1, -2, 0, 0, 0, 0), 1000.0, 0.0},
    {"MPa", DIMS(-1, 1, -2, 0, 0, 0, 0), 1e6, 0.0},
    {"bar", DIMS(-1, 1, -2, 0, 0, 0, 0), 1e5, 0.0},
    {"atm", DIMS(-1, 1, -2, 0, 0, 0, 0), 101325.0, 0.0},
    {"psi", DIMS(-1, 1, -2, 0, 0, 0, 0), 6894.757293168, 0.0},
    {"C", DIMS(0, 0, 1, 1, 0, 0, 0), 1.0, 0.0},
    {"V", DIMS(2, 1, -3, -1, 0, 0, 0), 1.0, 0.0},
    {"ohm", DIMS(2, 1, -3, -2, 0, 0, 0), 1.0, 0.0},
    {"kOhm", DIMS(2, 1, -3, -2, 0, 0, 0), 1000.0, 0.0},
    {"F", DIMS(-2, -1, 4, 2, 0, 0, 0), 1.0, 0.0},
    {"H", DIMS(2, 1, -2, -2, 0, 0, 0), 1.0, 0.0},
    {"T", DIMS(0, 1, -2, -1, 0, 0, 0), 1.0, 0.0},
    {"Wb", DIMS(2, 1, -2, -1, 0, 0, 0), 1.0, 0.0},
    {"S", DIMS(-2, -1, 3, 2, 0, 0, 0), 1.0, 0.0},
    {"L", DIMS(3, 0, 0, 0, 0, 0, 0), 0.001, 0.0},
    {"l", DIMS(3, 0, 0, 0, 0, 0, 0), 0.001, 0.0},
    {"mL", DIMS(3, 0, 0, 0, 0, 0, 0), 1e-6, 0.0},
    {"dL", DIMS(3, 0, 0, 0, 0, 0, 0), 1e-4, 0.0},
    {"eV", DIMS(2, 1, -2, 0, 0, 0, 0), 1.602176634e-19, 0.0},
    {"keV", DIMS(2, 1, -2, 0, 0, 0, 0), 1.602176634e-16, 0.0},
    {"MeV", DIMS(2, 1, -2, 0, 0, 0, 0), 1.602176634e-13, 0.0},
    {"mph", DIMS(1, 0, -1, 0, 0, 0, 0), 0.44704, 0.0},
    {"rad", DIMS(0, 0, 0, 0, 0, 0, 0), 1.0, 0.0},
    {"m2", DIMS(2, 0, 0, 0, 0, 0, 0), 1.0, 0.0},
    {"cm2", DIMS(2, 0, 0, 0, 0, 0, 0), 1e-4, 0.0},
    {"m3", DIMS(3, 0, 0, 0, 0, 0, 0), 1.0, 0.0},
};

constexpr int kUnitCount = static_cast<int>(sizeof(kUnits) / sizeof(kUnits[0]));

constexpr struct {
  const char* prefix;
  double scale;
} kPrefixes[] = {
    {"da", 1e1}, {"k", 1e3},  {"M", 1e6},  {"G", 1e9},  {"d", 1e-1},
    {"c", 1e-2}, {"m", 1e-3}, {"u", 1e-6}, {"n", 1e-9}, {"p", 1e-12},
};

constexpr struct {
  const char* name;
  double value;
  int8_t dims[kUnitDimensionCount];
  const char* num;
  const char* den;
  double scale;
} kConstants[] = {
    {"c", 299792458.0, DIMS(1, 0, -1, 0, 0, 0, 0), "m", "s", 1.0},
    {"gravity", 9.80665, DIMS(1, 0, -2, 0, 0, 0, 0), "m", "s\xC2\xB2", 1.0},
    {"g0", 9.80665, DIMS(1, 0, -2, 0, 0, 0, 0), "m", "s\xC2\xB2", 1.0},
    {"G", 6.67430e-11, DIMS(3, -1, -2, 0, 0, 0, 0), nullptr, nullptr, 1.0},
    {"h", 6.62607015e-34, DIMS(2, 1, -1, 0, 0, 0, 0), "J", "s", 1.0},
    {"h_P", 6.62607015e-34, DIMS(2, 1, -1, 0, 0, 0, 0), "J", "s", 1.0},
    {"planck", 6.62607015e-34, DIMS(2, 1, -1, 0, 0, 0, 0), "J", "s", 1.0},
    {"hbar", 1.0545718176461565e-34, DIMS(2, 1, -1, 0, 0, 0, 0), "J", "s", 1.0},
    {"k_B", 1.380649e-23, DIMS(2, 1, -2, 0, -1, 0, 0), "J", "K", 1.0},
    {"N_A", 6.02214076e23, DIMS(0, 0, 0, 0, 0, -1, 0), nullptr, nullptr, 1.0},
    {"R", 8.31446261815324, DIMS(2, 1, -2, 0, -1, -1, 0), "J", "mol*K", 1.0},
    {"eV", 1.602176634e-19, DIMS(2, 1, -2, 0, 0, 0, 0), "J", nullptr, 1.0},
    {"epsilon0", 8.8541878128e-12, DIMS(-3, -1, 4, 2, 0, 0, 0), nullptr, nullptr, 1.0},
    {"mu0", 1.25663706212e-6, DIMS(1, 1, -2, -2, 0, 0, 0), nullptr, nullptr, 1.0},
    {"alpha", 7.2973525693e-3, DIMS(0, 0, 0, 0, 0, 0, 0), nullptr, nullptr, 1.0},
    {"m_e", 9.1093837015e-31, DIMS(0, 1, 0, 0, 0, 0, 0), "kg", nullptr, 1.0},
    {"m_p", 1.67262192369e-27, DIMS(0, 1, 0, 0, 0, 0, 0), "kg", nullptr, 1.0},
};

constexpr int kConstantCount = static_cast<int>(sizeof(kConstants) / sizeof(kConstants[0]));

bool nameEquals(const char* name, const int length, const char* target) {
  const int targetLength = static_cast<int>(std::strlen(target));
  return length == targetLength && std::memcmp(name, target, static_cast<size_t>(length)) == 0;
}

constexpr const char* kBaseSymbols[kUnitDimensionCount] = {"m", "kg", "s", "A", "K", "mol", "cd"};

}  // namespace

bool unitFromName(const char* name, const int length, UnitDef& out, uint16_t& unitId) {
  if (name == nullptr || length <= 0) return false;
  for (int i = 0; i < kUnitCount; ++i) {
    if (nameEquals(name, length, kUnits[i].symbol)) {
      out = kUnits[i];
      unitId = static_cast<uint16_t>(i + 1);
      return true;
    }
  }
  for (const auto& prefix : kPrefixes) {
    const int prefixLength = static_cast<int>(std::strlen(prefix.prefix));
    if (length <= prefixLength || std::memcmp(name, prefix.prefix, static_cast<size_t>(prefixLength)) != 0) continue;
    const int restLength = length - prefixLength;
    for (int i = 0; i < kUnitCount; ++i) {
      if (!nameEquals(name + prefixLength, restLength, kUnits[i].symbol)) continue;
      out = kUnits[i];
      out.scale *= prefix.scale;
      unitId = static_cast<uint16_t>(i + 1);
      return true;
    }
  }
  return false;
}

const UnitDef* unitById(const uint16_t unitId) {
  if (unitId == 0 || unitId > static_cast<uint16_t>(kUnitCount)) return nullptr;
  return &kUnits[unitId - 1];
}

const char* unitSymbol(const uint16_t unitId) {
  const UnitDef* def = unitById(unitId);
  return def != nullptr ? def->symbol : "";
}

bool unitDimsCompatible(const int8_t* left, const int8_t* right) {
  for (int i = 0; i < kUnitDimensionCount; ++i) {
    if (left[i] != right[i]) return false;
  }
  return true;
}

void unitCombineDims(const int8_t* left, const int8_t* right, int8_t* out, const int sign) {
  for (int i = 0; i < kUnitDimensionCount; ++i) {
    int value = left[i] + sign * right[i];
    if (value < -127) value = -127;
    if (value > 127) value = 127;
    out[i] = static_cast<int8_t>(value);
  }
}

double unitToSI(const double value, const UnitDef& def) { return value * def.scale + def.offset; }

double unitFromSI(const double siValue, const UnitDef& def) { return (siValue - def.offset) / def.scale; }

UnitQuantity makeUnitQuantity(const double siValue, const UnitDef& def, const uint16_t unitId) {
  UnitQuantity out;
  out.siValue = siValue;
  out.displayScale = def.scale;
  for (int i = 0; i < kUnitDimensionCount; ++i) out.dims[i] = def.dims[i];
  out.numUnit = unitId;
  out.denUnit = 0;
  return out;
}

UnitQuantity unitMultiply(const UnitQuantity& left, const UnitQuantity& right) {
  UnitQuantity out;
  out.siValue = left.siValue * right.siValue;
  unitCombineDims(left.dims, right.dims, out.dims, 1);
  bool leftSimple = left.denUnit == 0;
  bool rightSimple = right.denUnit == 0;
  if (leftSimple && rightSimple && left.numUnit != 0 && right.numUnit == 0) {
    out.numUnit = left.numUnit;
    out.displayScale = left.displayScale;
  } else if (leftSimple && rightSimple && left.numUnit == 0 && right.numUnit != 0) {
    out.numUnit = right.numUnit;
    out.displayScale = right.displayScale;
  } else {
    out.numUnit = 0;
    out.denUnit = 0;
    out.displayScale = 1.0;
  }
  return out;
}

UnitQuantity unitDivide(const UnitQuantity& left, const UnitQuantity& right, bool& divisionByZero) {
  UnitQuantity out;
  if (right.siValue == 0.0) {
    divisionByZero = true;
    return out;
  }
  divisionByZero = false;
  out.siValue = left.siValue / right.siValue;
  unitCombineDims(left.dims, right.dims, out.dims, -1);
  if (left.denUnit == 0 && right.denUnit == 0 && left.numUnit != 0 && right.numUnit != 0) {
    out.numUnit = left.numUnit;
    out.denUnit = right.numUnit;
    const UnitDef* numDef = unitById(out.numUnit);
    const UnitDef* denDef = unitById(out.denUnit);
    const double numScale = numDef != nullptr ? numDef->scale : 1.0;
    const double denScale = denDef != nullptr ? denDef->scale : 1.0;
    out.displayScale = numScale / denScale;
  } else {
    out.numUnit = 0;
    out.denUnit = 0;
    out.displayScale = 1.0;
  }
  return out;
}

int formatUnitDims(const int8_t* dims, char* out, const size_t size) {
  if (out == nullptr || size == 0) return 0;
  out[0] = '\0';
  size_t used = 0;
  bool any = false;
  for (int i = 0; i < kUnitDimensionCount; ++i) {
    if (dims[i] == 0) continue;
    const char* symbol = kBaseSymbols[i];
    const int exponent = dims[i];
    char part[32];
    int written = 0;
    if (exponent == 1) {
      written = std::snprintf(part, sizeof(part), "%s%s", any ? "*" : "", symbol);
    } else {
      written = std::snprintf(part, sizeof(part), "%s%s^%d", any ? "*" : "", symbol, exponent);
    }
    if (written <= 0 || used + static_cast<size_t>(written) >= size) return 0;
    std::memcpy(out + used, part, static_cast<size_t>(written));
    used += static_cast<size_t>(written);
    out[used] = '\0';
    any = true;
  }
  if (!any) {
    if (size < 2) return 0;
    out[0] = '1';
    out[1] = '\0';
    return 1;
  }
  return static_cast<int>(used);
}

int formatUnitValue(const UnitQuantity& quantity, const NumberFormatSettings& settings, char* out, const size_t size) {
  if (out == nullptr || size == 0) return 0;
  out[0] = '\0';
  double value = quantity.siValue;
  if (quantity.numUnit != 0 && quantity.denUnit == 0) {
    const UnitDef* def = unitById(quantity.numUnit);
    if (def != nullptr) value = unitFromSI(quantity.siValue, *def);
  } else if (quantity.displayScale != 0.0) {
    value = quantity.siValue / quantity.displayScale;
  }
  char number[48];
  const int written = formatNumber(value, number, sizeof(number), settings);
  if (written <= 0) return 0;
  char unitText[96];
  unitText[0] = '\0';
  if (quantity.numUnit != 0) {
    const char* numSymbol = unitSymbol(quantity.numUnit);
    if (quantity.denUnit != 0) {
      const char* denSymbol = unitSymbol(quantity.denUnit);
      std::snprintf(unitText, sizeof(unitText), "%s/%s", numSymbol, denSymbol);
    } else {
      std::snprintf(unitText, sizeof(unitText), "%s", numSymbol);
    }
  } else if (quantity.denUnit != 0) {
    std::snprintf(unitText, sizeof(unitText), "1/%s", unitSymbol(quantity.denUnit));
  } else {
    bool dimensionless = true;
    for (int i = 0; i < kUnitDimensionCount; ++i) {
      if (quantity.dims[i] != 0) dimensionless = false;
    }
    if (!dimensionless) {
      if (formatUnitDims(quantity.dims, unitText, sizeof(unitText)) == 0) unitText[0] = '\0';
    }
  }
  if (unitText[0] == '\0') {
    return std::snprintf(out, size, "%s", number);
  }
  return std::snprintf(out, size, "%s %s", number, unitText);
}

bool lookupPhysicalConstant(const char* name, const int length, PhysicalConstant& out) {
  if (name == nullptr || length <= 0) return false;
  for (int i = 0; i < kConstantCount; ++i) {
    if (!nameEquals(name, length, kConstants[i].name)) continue;
    out.name = kConstants[i].name;
    out.siValue = kConstants[i].value;
    for (int d = 0; d < kUnitDimensionCount; ++d) out.dims[d] = kConstants[i].dims[d];
    out.numSymbol = kConstants[i].num;
    out.denSymbol = kConstants[i].den;
    out.displayScale = kConstants[i].scale;
    return true;
  }
  return false;
}

UnitQuantity makeConstantQuantity(const PhysicalConstant& constant) {
  UnitQuantity out;
  out.siValue = constant.siValue;
  out.displayScale = constant.displayScale;
  for (int i = 0; i < kUnitDimensionCount; ++i) out.dims[i] = constant.dims[i];
  out.numUnit = 0;
  out.denUnit = 0;
  if (constant.numSymbol != nullptr) {
    UnitDef def;
    uint16_t id = 0;
    if (unitFromName(constant.numSymbol, static_cast<int>(std::strlen(constant.numSymbol)), def, id)) {
      out.numUnit = id;
      out.displayScale = def.scale;
    }
  }
  if (constant.denSymbol != nullptr) {
    UnitDef def;
    uint16_t id = 0;
    if (unitFromName(constant.denSymbol, static_cast<int>(std::strlen(constant.denSymbol)), def, id)) {
      out.denUnit = id;
      if (out.numUnit != 0) {
        const UnitDef* numDef = unitById(out.numUnit);
        out.displayScale = (numDef != nullptr ? numDef->scale : 1.0) / def.scale;
      }
    }
  }
  return out;
}

}  // namespace calc
