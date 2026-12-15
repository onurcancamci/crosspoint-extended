#pragma once

#include <cstdint>

#include "CalcValue.h"

namespace calc {

constexpr int kMaxCasNodes = 512;
constexpr int kMaxCasNameBytes = 512;
constexpr int kMaxCasPolyDegree = 16;
constexpr uint16_t kCasInvalid = 0xFFFF;

enum class CasKind : uint8_t { Invalid = 0, Number, Symbol, Add, Mul, Pow, Func };

struct CasNode {
  CasKind kind = CasKind::Invalid;
  uint8_t op = 0;
  uint16_t a = kCasInvalid;
  uint16_t b = kCasInvalid;
  uint16_t nameOffset = 0;
  uint8_t nameLength = 0;
  RationalNumber rational{0, 1};
};

struct CasWorkspace {
  CasNode nodes[kMaxCasNodes];
  char names[kMaxCasNameBytes];
  uint16_t count = 0;
  uint16_t nameUsed = 0;

  void reset() {
    count = 0;
    nameUsed = 0;
  }
};

struct CasPoly {
  int degree = 0;
  RationalNumber coeff[kMaxCasPolyDegree + 1];

  CasPoly() {
    for (int i = 0; i <= kMaxCasPolyDegree; ++i) coeff[i] = RationalNumber{0, 1};
  }
};

struct Ast;

uint16_t casFromAst(const Ast& ast, uint8_t nodeIndex, CasWorkspace& workspace);
int formatCas(const CasWorkspace& workspace, uint16_t root, char* out, size_t size);
int formatCasValue(const CasWorkspace& workspace, uint16_t root, char* out, size_t size,
                   const NumberFormatSettings& settings);

bool casSimplify(const CasWorkspace& source, uint16_t root, CasWorkspace& target, uint16_t& out);
bool casExpand(const CasWorkspace& source, uint16_t root, CasWorkspace& target, uint16_t& out);
bool casFactor(const CasWorkspace& source, uint16_t root, CasWorkspace& target, uint16_t& out);
bool casDifferentiate(const CasWorkspace& source, uint16_t root, const char* variable, CasWorkspace& target,
                      uint16_t& out);
bool casIntegrate(const CasWorkspace& source, uint16_t root, const char* variable, CasWorkspace& target, uint16_t& out);
bool casLimitAt(CasWorkspace& workspace, uint16_t root, const char* variable, const RationalNumber& point,
                bool& resolved, bool& exists, RationalNumber& result);
bool casToPoly(const CasWorkspace& workspace, uint16_t root, const char* variable, CasPoly& out);
uint16_t casFromPoly(CasWorkspace& workspace, const CasPoly& poly, const char* variable);

}  // namespace calc
