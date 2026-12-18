#include "CalcCas.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "CalcBuiltins.h"
#include "CalcParser.h"
#include "CalcRational.h"

namespace calc {
namespace {

static_assert(static_cast<int>(FunctionId::Count) < 256, "CAS function op must fit in uint8_t");

constexpr int kMaxTerms = 32;

int utf8EncodeCodepointLocal(const uint32_t codepoint, char* out) {
  if (codepoint < 0x80) {
    out[0] = static_cast<char>(codepoint);
    return 1;
  }
  if (codepoint < 0x800) {
    out[0] = static_cast<char>(0xC0 | (codepoint >> 6));
    out[1] = static_cast<char>(0x80 | (codepoint & 0x3F));
    return 2;
  }
  out[0] = static_cast<char>(0xE0 | (codepoint >> 12));
  out[1] = static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
  out[2] = static_cast<char>(0x80 | (codepoint & 0x3F));
  return 3;
}

uint16_t allocNode(CasWorkspace& workspace, const CasKind kind) {
  if (workspace.count >= kMaxCasNodes) return kCasInvalid;
  const uint16_t index = workspace.count++;
  workspace.nodes[index] = CasNode{};
  workspace.nodes[index].kind = kind;
  return index;
}

uint16_t storeCasName(CasWorkspace& workspace, const char* name, const int length) {
  if (name == nullptr || length <= 0 || workspace.nameUsed + length > kMaxCasNameBytes) return kCasInvalid;
  const uint16_t offset = workspace.nameUsed;
  std::memcpy(workspace.names + offset, name, static_cast<size_t>(length));
  workspace.nameUsed = static_cast<uint16_t>(workspace.nameUsed + length);
  return offset;
}

const char* casName(const CasWorkspace& workspace, const uint16_t nodeIndex, int& length) {
  const CasNode& node = workspace.nodes[nodeIndex];
  length = node.nameLength;
  if (length <= 0 || node.nameOffset + length > kMaxCasNameBytes) return nullptr;
  return workspace.names + node.nameOffset;
}

uint16_t casNumber(CasWorkspace& workspace, const RationalNumber& value) {
  if (value.denominator == 0) return kCasInvalid;
  const uint16_t index = allocNode(workspace, CasKind::Number);
  if (index == kCasInvalid) return kCasInvalid;
  workspace.nodes[index].rational = value;
  return index;
}

uint16_t casInt(CasWorkspace& workspace, const int64_t value) { return casNumber(workspace, RationalNumber{value, 1}); }

uint16_t casSymbol(CasWorkspace& workspace, const char* name, const int length) {
  if (name == nullptr || length <= 0) return kCasInvalid;
  for (uint16_t i = 0; i < workspace.count; ++i) {
    const CasNode& node = workspace.nodes[i];
    if (node.kind != CasKind::Symbol || node.nameLength != length) continue;
    int existingLength = 0;
    const char* existing = casName(workspace, i, existingLength);
    if (existing != nullptr && std::memcmp(existing, name, static_cast<size_t>(length)) == 0) return i;
  }
  const uint16_t offset = storeCasName(workspace, name, length);
  if (offset == kCasInvalid) return kCasInvalid;
  const uint16_t index = allocNode(workspace, CasKind::Symbol);
  if (index == kCasInvalid) return kCasInvalid;
  workspace.nodes[index].nameOffset = offset;
  workspace.nodes[index].nameLength = static_cast<uint8_t>(length);
  return index;
}

bool isNumber(const CasWorkspace& workspace, const uint16_t index) {
  return index != kCasInvalid && index < workspace.count && workspace.nodes[index].kind == CasKind::Number;
}

const RationalNumber* numberValue(const CasWorkspace& workspace, const uint16_t index) {
  if (!isNumber(workspace, index)) return nullptr;
  return &workspace.nodes[index].rational;
}

bool isNumberEqual(const CasWorkspace& workspace, const uint16_t index, const int64_t value) {
  const RationalNumber* number = numberValue(workspace, index);
  return number != nullptr && number->denominator == 1 && number->numerator == value;
}

bool casEqual(const CasWorkspace& workspace, const uint16_t left, const uint16_t right) {
  if (left == right) return true;
  if (left >= workspace.count || right >= workspace.count) return false;
  const CasNode& a = workspace.nodes[left];
  const CasNode& b = workspace.nodes[right];
  if (a.kind != b.kind) return false;
  switch (a.kind) {
    case CasKind::Number:
      return a.rational.numerator == b.rational.numerator && a.rational.denominator == b.rational.denominator;
    case CasKind::Symbol: {
      if (a.nameLength != b.nameLength) return false;
      int la = 0;
      int lb = 0;
      const char* na = casName(workspace, left, la);
      const char* nb = casName(workspace, right, lb);
      return na != nullptr && nb != nullptr && std::memcmp(na, nb, a.nameLength) == 0;
    }
    case CasKind::Func:
      return a.op == b.op && casEqual(workspace, a.a, b.a);
    case CasKind::Pow:
      return casEqual(workspace, a.a, b.a) && casEqual(workspace, a.b, b.b);
    case CasKind::Add:
    case CasKind::Mul:
      return casEqual(workspace, a.a, b.a) && casEqual(workspace, a.b, b.b);
    default:
      return false;
  }
}

int casCompare(const CasWorkspace& workspace, const uint16_t left, const uint16_t right) {
  if (casEqual(workspace, left, right)) return 0;
  if (left >= workspace.count || right >= workspace.count) return left < right ? -1 : 1;
  const CasNode& a = workspace.nodes[left];
  const CasNode& b = workspace.nodes[right];
  if (static_cast<int>(a.kind) != static_cast<int>(b.kind)) {
    return static_cast<int>(a.kind) < static_cast<int>(b.kind) ? -1 : 1;
  }
  switch (a.kind) {
    case CasKind::Number:
      return compareRational(a.rational, b.rational);
    case CasKind::Symbol:
      if (a.nameLength != b.nameLength) return a.nameLength < b.nameLength ? -1 : 1;
      {
        int la = 0;
        int lb = 0;
        const char* na = casName(workspace, left, la);
        const char* nb = casName(workspace, right, lb);
        const int cmp = na != nullptr && nb != nullptr ? std::memcmp(na, nb, a.nameLength) : 0;
        if (cmp != 0) return cmp < 0 ? -1 : 1;
      }
      return 0;
    case CasKind::Func:
      if (a.op != b.op) return a.op < b.op ? -1 : 1;
      return casCompare(workspace, a.a, b.a);
    case CasKind::Pow: {
      const int cmp = casCompare(workspace, a.a, b.a);
      if (cmp != 0) return cmp;
      return casCompare(workspace, a.b, b.b);
    }
    case CasKind::Add:
    case CasKind::Mul: {
      const int leftCmp = casCompare(workspace, a.a, b.a);
      if (leftCmp != 0) return leftCmp;
      return casCompare(workspace, a.b, b.b);
    }
    default:
      return 0;
  }
}

uint16_t makeBinaryRaw(CasWorkspace& workspace, const CasKind kind, const uint16_t a, const uint16_t b) {
  if (a == kCasInvalid || b == kCasInvalid) return kCasInvalid;
  const uint16_t index = allocNode(workspace, kind);
  if (index == kCasInvalid) return kCasInvalid;
  workspace.nodes[index].a = a;
  workspace.nodes[index].b = b;
  return index;
}

uint16_t casAdd(CasWorkspace& workspace, uint16_t left, uint16_t right);

uint16_t makeCoeffTerm(CasWorkspace& workspace, const RationalNumber& coeff, const uint16_t base) {
  if (base == kCasInvalid) return casNumber(workspace, coeff);
  if (coeff.numerator == 1 && coeff.denominator == 1) return base;
  if (coeff.numerator == -1 && coeff.denominator == 1) {
    const uint16_t minusOne = casInt(workspace, -1);
    return makeBinaryRaw(workspace, CasKind::Mul, minusOne, base);
  }
  const uint16_t number = casNumber(workspace, coeff);
  return makeBinaryRaw(workspace, CasKind::Mul, number, base);
}

struct AddTerm {
  RationalNumber coeff{0, 1};
  uint16_t base = kCasInvalid;
};

void flattenAdd(const CasWorkspace& workspace, uint16_t node, uint16_t* out, int& count, bool& overflow) {
  if (node == kCasInvalid || overflow || node >= workspace.count) return;
  const CasNode& current = workspace.nodes[node];
  if (current.kind == CasKind::Add) {
    flattenAdd(workspace, current.a, out, count, overflow);
    flattenAdd(workspace, current.b, out, count, overflow);
    return;
  }
  if (count >= kMaxTerms) {
    overflow = true;
    return;
  }
  out[count++] = node;
}

uint16_t casAdd(CasWorkspace& workspace, const uint16_t left, const uint16_t right) {
  if (left == kCasInvalid || right == kCasInvalid) return kCasInvalid;
  uint16_t flat[64] = {};
  int flatCount = 0;
  bool overflow = false;
  flattenAdd(workspace, left, flat, flatCount, overflow);
  flattenAdd(workspace, right, flat, flatCount, overflow);
  if (overflow) return kCasInvalid;
  AddTerm terms[kMaxTerms];
  int termCount = 0;
  RationalNumber constant{0, 1};
  for (int i = 0; i < flatCount; ++i) {
    const uint16_t node = flat[i];
    const CasNode& current = workspace.nodes[node];
    if (current.kind == CasKind::Number) {
      RationalNumber sum;
      if (!rationalAdd(constant, current.rational, sum)) return kCasInvalid;
      constant = sum;
      continue;
    }
    RationalNumber coeff{1, 1};
    uint16_t base = node;
    if (current.kind == CasKind::Mul) {
      const RationalNumber* na = numberValue(workspace, current.a);
      const RationalNumber* nb = numberValue(workspace, current.b);
      if (na != nullptr) {
        coeff = *na;
        base = current.b;
      } else if (nb != nullptr) {
        coeff = *nb;
        base = current.a;
      }
    }
    bool merged = false;
    for (int j = 0; j < termCount; ++j) {
      if (!casEqual(workspace, terms[j].base, base)) continue;
      RationalNumber sum;
      if (!rationalAdd(terms[j].coeff, coeff, sum)) return kCasInvalid;
      terms[j].coeff = sum;
      merged = true;
      break;
    }
    if (!merged && termCount < kMaxTerms) {
      terms[termCount].coeff = coeff;
      terms[termCount].base = base;
      ++termCount;
    }
  }
  int write = 0;
  for (int i = 0; i < termCount; ++i) {
    if (terms[i].coeff.numerator == 0) continue;
    terms[write++] = terms[i];
  }
  termCount = write;
  for (int i = 1; i < termCount; ++i) {
    const AddTerm value = terms[i];
    int j = i - 1;
    while (j >= 0 && casCompare(workspace, value.base, terms[j].base) > 0) {
      terms[j + 1] = terms[j];
      --j;
    }
    terms[j + 1] = value;
  }
  uint16_t result = kCasInvalid;
  for (int i = 0; i < termCount; ++i) {
    const uint16_t term = makeCoeffTerm(workspace, terms[i].coeff, terms[i].base);
    if (term == kCasInvalid) return kCasInvalid;
    result = result == kCasInvalid ? term : makeBinaryRaw(workspace, CasKind::Add, result, term);
  }
  if (constant.numerator != 0 || result == kCasInvalid) {
    const uint16_t constantNode = casNumber(workspace, constant);
    result = result == kCasInvalid ? constantNode : makeBinaryRaw(workspace, CasKind::Add, result, constantNode);
  }
  return result;
}

void flattenMul(const CasWorkspace& workspace, uint16_t node, uint16_t* out, int& count, bool& overflow) {
  if (node == kCasInvalid || overflow || node >= workspace.count) return;
  const CasNode& current = workspace.nodes[node];
  if (current.kind == CasKind::Mul) {
    flattenMul(workspace, current.a, out, count, overflow);
    flattenMul(workspace, current.b, out, count, overflow);
    return;
  }
  if (count >= kMaxTerms * 2) {
    overflow = true;
    return;
  }
  out[count++] = node;
}

uint16_t casMul(CasWorkspace& workspace, const uint16_t left, const uint16_t right) {
  if (left == kCasInvalid || right == kCasInvalid) return kCasInvalid;
  uint16_t flat[64] = {};
  int flatCount = 0;
  bool overflow = false;
  flattenMul(workspace, left, flat, flatCount, overflow);
  flattenMul(workspace, right, flat, flatCount, overflow);
  if (overflow) return kCasInvalid;
  RationalNumber coeff{1, 1};
  uint16_t bases[kMaxTerms] = {};
  RationalNumber exponents[kMaxTerms];
  int factorCount = 0;
  for (int i = 0; i < flatCount; ++i) {
    const uint16_t node = flat[i];
    const CasNode& current = workspace.nodes[node];
    if (current.kind == CasKind::Number) {
      RationalNumber product;
      if (!rationalMul(coeff, current.rational, product)) return kCasInvalid;
      coeff = product;
      continue;
    }
    uint16_t base = node;
    RationalNumber exponent{1, 1};
    if (current.kind == CasKind::Pow) {
      const RationalNumber* expValue = numberValue(workspace, current.b);
      if (expValue != nullptr) {
        base = current.a;
        exponent = *expValue;
      }
    }
    bool merged = false;
    for (int j = 0; j < factorCount; ++j) {
      if (!casEqual(workspace, bases[j], base)) continue;
      RationalNumber sum;
      if (!rationalAdd(exponents[j], exponent, sum)) return kCasInvalid;
      exponents[j] = sum;
      merged = true;
      break;
    }
    if (!merged) {
      if (factorCount >= kMaxTerms) return kCasInvalid;
      bases[factorCount] = base;
      exponents[factorCount] = exponent;
      ++factorCount;
    }
  }
  if (coeff.numerator == 0) return casInt(workspace, 0);
  int write = 0;
  for (int i = 0; i < factorCount; ++i) {
    if (exponents[i].numerator == 0) continue;
    bases[write] = bases[i];
    exponents[write] = exponents[i];
    ++write;
  }
  factorCount = write;
  for (int i = 1; i < factorCount; ++i) {
    const uint16_t base = bases[i];
    const RationalNumber exponent = exponents[i];
    int j = i - 1;
    while (j >= 0 && casCompare(workspace, base, bases[j]) < 0) {
      bases[j + 1] = bases[j];
      exponents[j + 1] = exponents[j];
      --j;
    }
    bases[j + 1] = base;
    exponents[j + 1] = exponent;
  }
  uint16_t result = kCasInvalid;
  if (coeff.numerator != 1 || coeff.denominator != 1 || factorCount == 0) {
    result = casNumber(workspace, coeff);
  }
  for (int i = 0; i < factorCount; ++i) {
    uint16_t factor = bases[i];
    if (!(exponents[i].numerator == 1 && exponents[i].denominator == 1)) {
      const uint16_t exponentNode = casNumber(workspace, exponents[i]);
      factor = makeBinaryRaw(workspace, CasKind::Pow, bases[i], exponentNode);
      if (factor == kCasInvalid) return kCasInvalid;
    }
    result = result == kCasInvalid ? factor : makeBinaryRaw(workspace, CasKind::Mul, result, factor);
    if (result == kCasInvalid) return kCasInvalid;
  }
  return result;
}

uint16_t casPow(CasWorkspace& workspace, const uint16_t base, const uint16_t exponent) {
  if (base == kCasInvalid || exponent == kCasInvalid) return kCasInvalid;
  const RationalNumber* expValue = numberValue(workspace, exponent);
  const RationalNumber* baseValue = numberValue(workspace, base);
  if (expValue != nullptr && baseValue != nullptr) {
    if (expValue->numerator == 0) return casInt(workspace, 1);
    if (baseValue->numerator == 0) {
      if (expValue->numerator > 0) return casInt(workspace, 0);
      return kCasInvalid;
    }
    if (baseValue->numerator == 1 && baseValue->denominator == 1) return casInt(workspace, 1);
  }
  if (expValue != nullptr) {
    if (expValue->numerator == 0) return casInt(workspace, 1);
    if (expValue->denominator == 1 && expValue->numerator == 1) return base;
    if (baseValue != nullptr && expValue->denominator == 1) {
      RationalNumber result;
      CalcError error = CalcError::None;
      if (!rationalPow(*baseValue, expValue->numerator, result, error)) return kCasInvalid;
      return casNumber(workspace, result);
    }
  }
  const CasNode& baseNode = workspace.nodes[base];
  if (baseNode.kind == CasKind::Pow) {
    const uint16_t multipliedExponent = casMul(workspace, baseNode.b, exponent);
    if (multipliedExponent == kCasInvalid) return kCasInvalid;
    return casPow(workspace, baseNode.a, multipliedExponent);
  }
  return makeBinaryRaw(workspace, CasKind::Pow, base, exponent);
}

uint16_t casFunc(CasWorkspace& workspace, const FunctionId id, const uint16_t arg) {
  if (arg == kCasInvalid) return kCasInvalid;
  if (isNumberEqual(workspace, arg, 0)) {
    switch (id) {
      case FunctionId::Sin:
      case FunctionId::Tan:
      case FunctionId::Sinh:
      case FunctionId::Tanh:
      case FunctionId::Asin:
      case FunctionId::Atan:
      case FunctionId::Asinh:
      case FunctionId::Atanh:
      case FunctionId::Abs:
        return casInt(workspace, 0);
      case FunctionId::Cos:
      case FunctionId::Cosh:
      case FunctionId::Exp:
        return casInt(workspace, 1);
      case FunctionId::Sqrt:
        return casInt(workspace, 0);
      default:
        break;
    }
  }
  if (isNumberEqual(workspace, arg, 1)) {
    switch (id) {
      case FunctionId::Ln:
      case FunctionId::Log10:
      case FunctionId::Log2:
      case FunctionId::Abs:
      case FunctionId::Sqrt:
        return casInt(workspace, id == FunctionId::Sqrt ? 1 : 0);
      default:
        break;
    }
  }
  const CasNode& argNode = workspace.nodes[arg];
  if (id == FunctionId::Ln && argNode.kind == CasKind::Func && argNode.op == static_cast<uint8_t>(FunctionId::Exp)) {
    return argNode.a;
  }
  if (id == FunctionId::Exp && argNode.kind == CasKind::Func && argNode.op == static_cast<uint8_t>(FunctionId::Ln)) {
    return argNode.a;
  }
  if (id == FunctionId::Abs) {
    const RationalNumber* value = numberValue(workspace, arg);
    if (value != nullptr) {
      return casNumber(workspace,
                       RationalNumber{value->numerator < 0 ? -value->numerator : value->numerator, value->denominator});
    }
  }
  const uint16_t index = allocNode(workspace, CasKind::Func);
  if (index == kCasInvalid) return kCasInvalid;
  workspace.nodes[index].op = static_cast<uint8_t>(id);
  workspace.nodes[index].a = arg;
  return index;
}

uint16_t copyCas(const CasWorkspace& source, const uint16_t node, CasWorkspace& target) {
  if (node == kCasInvalid || node >= source.count) return kCasInvalid;
  if (&source == &target) return node;
  const CasNode& current = source.nodes[node];
  switch (current.kind) {
    case CasKind::Number:
      return casNumber(target, current.rational);
    case CasKind::Symbol: {
      int length = 0;
      const char* name = casName(source, node, length);
      return casSymbol(target, name, length);
    }
    case CasKind::Add:
    case CasKind::Mul:
    case CasKind::Pow: {
      const uint16_t a = copyCas(source, current.a, target);
      const uint16_t b = copyCas(source, current.b, target);
      if (a == kCasInvalid || b == kCasInvalid) return kCasInvalid;
      if (current.kind == CasKind::Pow) return casPow(target, a, b);
      if (current.kind == CasKind::Add) return casAdd(target, a, b);
      return casMul(target, a, b);
    }
    case CasKind::Func: {
      const uint16_t a = copyCas(source, current.a, target);
      return casFunc(target, static_cast<FunctionId>(current.op), a);
    }
    default:
      return kCasInvalid;
  }
}

bool casDependsOn(const CasWorkspace& workspace, const uint16_t node, const char* variable) {
  if (node == kCasInvalid || node >= workspace.count) return false;
  const CasNode& current = workspace.nodes[node];
  switch (current.kind) {
    case CasKind::Number:
      return false;
    case CasKind::Symbol: {
      int length = 0;
      const char* name = casName(workspace, node, length);
      return name != nullptr && static_cast<int>(std::strlen(variable)) == length &&
             std::memcmp(name, variable, static_cast<size_t>(length)) == 0;
    }
    case CasKind::Func:
      return casDependsOn(workspace, current.a, variable);
    case CasKind::Pow:
      return casDependsOn(workspace, current.a, variable) || casDependsOn(workspace, current.b, variable);
    case CasKind::Add:
    case CasKind::Mul:
      return casDependsOn(workspace, current.a, variable) || casDependsOn(workspace, current.b, variable);
    default:
      return false;
  }
}

uint16_t simplifyNode(const CasWorkspace& source, const uint16_t node, CasWorkspace& target) {
  if (node == kCasInvalid || node >= source.count) return kCasInvalid;
  const CasNode& current = source.nodes[node];
  switch (current.kind) {
    case CasKind::Number:
      return casNumber(target, current.rational);
    case CasKind::Symbol: {
      int length = 0;
      const char* name = casName(source, node, length);
      return casSymbol(target, name, length);
    }
    case CasKind::Add:
    case CasKind::Mul: {
      const uint16_t a = simplifyNode(source, current.a, target);
      const uint16_t b = simplifyNode(source, current.b, target);
      if (a == kCasInvalid || b == kCasInvalid) return kCasInvalid;
      return current.kind == CasKind::Add ? casAdd(target, a, b) : casMul(target, a, b);
    }
    case CasKind::Pow: {
      const uint16_t a = simplifyNode(source, current.a, target);
      const uint16_t b = simplifyNode(source, current.b, target);
      return casPow(target, a, b);
    }
    case CasKind::Func: {
      const uint16_t a = simplifyNode(source, current.a, target);
      return casFunc(target, static_cast<FunctionId>(current.op), a);
    }
    default:
      return kCasInvalid;
  }
}

uint16_t expandMul(CasWorkspace& workspace, uint16_t left, uint16_t right) {
  uint16_t leftTerms[64] = {};
  uint16_t rightTerms[64] = {};
  int leftCount = 0;
  int rightCount = 0;
  bool overflow = false;
  flattenAdd(workspace, left, leftTerms, leftCount, overflow);
  flattenAdd(workspace, right, rightTerms, rightCount, overflow);
  if (overflow || leftCount == 0 || rightCount == 0 || leftCount * rightCount > 64) return kCasInvalid;
  uint16_t result = kCasInvalid;
  for (int i = 0; i < leftCount; ++i) {
    for (int j = 0; j < rightCount; ++j) {
      const uint16_t product = casMul(workspace, leftTerms[i], rightTerms[j]);
      if (product == kCasInvalid) return kCasInvalid;
      result = result == kCasInvalid ? product : casAdd(workspace, result, product);
      if (result == kCasInvalid) return kCasInvalid;
    }
  }
  return result;
}

uint16_t expandNode(const CasWorkspace& source, const uint16_t node, CasWorkspace& target) {
  if (node == kCasInvalid || node >= source.count) return kCasInvalid;
  const CasNode& current = source.nodes[node];
  switch (current.kind) {
    case CasKind::Number:
      return casNumber(target, current.rational);
    case CasKind::Symbol: {
      int length = 0;
      const char* name = casName(source, node, length);
      return casSymbol(target, name, length);
    }
    case CasKind::Add:
    case CasKind::Mul: {
      const uint16_t a = expandNode(source, current.a, target);
      const uint16_t b = expandNode(source, current.b, target);
      if (a == kCasInvalid || b == kCasInvalid) return kCasInvalid;
      if (current.kind == CasKind::Add) return casAdd(target, a, b);
      return expandMul(target, a, b);
    }
    case CasKind::Pow: {
      const uint16_t base = expandNode(source, current.a, target);
      const uint16_t exponent = expandNode(source, current.b, target);
      if (base == kCasInvalid || exponent == kCasInvalid) return kCasInvalid;
      const RationalNumber* expValue = numberValue(target, exponent);
      if (expValue != nullptr && expValue->denominator == 1 && expValue->numerator >= 0 && expValue->numerator <= 8) {
        uint16_t result = casInt(target, 1);
        for (int64_t i = 0; i < expValue->numerator; ++i) {
          result = expandMul(target, result, base);
          if (result == kCasInvalid) return kCasInvalid;
        }
        return result;
      }
      return casPow(target, base, exponent);
    }
    case CasKind::Func: {
      const uint16_t a = expandNode(source, current.a, target);
      return casFunc(target, static_cast<FunctionId>(current.op), a);
    }
    default:
      return kCasInvalid;
  }
}

bool rationalPolyMul(const CasPoly& a, const CasPoly& b, CasPoly& out) {
  out = CasPoly{};
  out.degree = a.degree + b.degree;
  if (out.degree > kMaxCasPolyDegree) return false;
  for (int i = 0; i <= a.degree; ++i) {
    for (int j = 0; j <= b.degree; ++j) {
      RationalNumber product;
      if (!rationalMul(a.coeff[i], b.coeff[j], product)) return false;
      RationalNumber sum;
      if (!rationalAdd(out.coeff[i + j], product, sum)) return false;
      out.coeff[i + j] = sum;
    }
  }
  return true;
}

bool rationalPolyAdd(const CasPoly& a, const CasPoly& b, CasPoly& out, const bool subtract) {
  out = CasPoly{};
  out.degree = a.degree > b.degree ? a.degree : b.degree;
  for (int i = 0; i <= out.degree; ++i) {
    const RationalNumber av = i <= a.degree ? a.coeff[i] : RationalNumber{0, 1};
    const RationalNumber bv = i <= b.degree ? b.coeff[i] : RationalNumber{0, 1};
    RationalNumber result;
    if (!(subtract ? rationalSub(av, bv, result) : rationalAdd(av, bv, result))) return false;
    out.coeff[i] = result;
  }
  while (out.degree > 0 && out.coeff[out.degree].numerator == 0) --out.degree;
  return true;
}

bool casNodeToPoly(const CasWorkspace& workspace, const uint16_t node, const char* variable, CasPoly& out,
                   const int depth = 0) {
  if (node == kCasInvalid || node >= workspace.count || depth > 64) return false;
  const CasNode& current = workspace.nodes[node];
  switch (current.kind) {
    case CasKind::Number:
      out = CasPoly{};
      out.degree = 0;
      out.coeff[0] = current.rational;
      return true;
    case CasKind::Symbol: {
      int length = 0;
      const char* name = casName(workspace, node, length);
      if (name == nullptr) return false;
      out = CasPoly{};
      if (static_cast<int>(std::strlen(variable)) == length &&
          std::memcmp(name, variable, static_cast<size_t>(length)) == 0) {
        out.degree = 1;
        out.coeff[0] = RationalNumber{0, 1};
        out.coeff[1] = RationalNumber{1, 1};
        return true;
      }
      out.degree = 0;
      out.coeff[0] = RationalNumber{0, 1};
      out.coeff[1] = RationalNumber{0, 1};
      return true;
    }
    case CasKind::Add:
    case CasKind::Mul: {
      CasPoly left;
      CasPoly right;
      if (!casNodeToPoly(workspace, current.a, variable, left, depth + 1) ||
          !casNodeToPoly(workspace, current.b, variable, right, depth + 1)) {
        return false;
      }
      if (current.kind == CasKind::Add) return rationalPolyAdd(left, right, out, false);
      return rationalPolyMul(left, right, out);
    }
    case CasKind::Pow: {
      CasPoly base;
      CasPoly exponent;
      if (!casNodeToPoly(workspace, current.a, variable, base, depth + 1) ||
          !casNodeToPoly(workspace, current.b, variable, exponent, depth + 1)) {
        return false;
      }
      if (exponent.degree != 0) return false;
      const RationalNumber exp = exponent.coeff[0];
      if (exp.denominator != 1 || exp.numerator < 0 || exp.numerator > kMaxCasPolyDegree) return false;
      CasPoly result;
      result.degree = 0;
      result.coeff[0] = RationalNumber{1, 1};
      for (int64_t i = 0; i < exp.numerator; ++i) {
        CasPoly next;
        if (!rationalPolyMul(result, base, next)) return false;
        result = next;
      }
      out = result;
      return true;
    }
    default:
      return false;
  }
}

uint16_t polyToCas(CasWorkspace& workspace, const CasPoly& poly, const char* variable) {
  uint16_t result = kCasInvalid;
  const uint16_t symbol = casSymbol(workspace, variable, static_cast<int>(std::strlen(variable)));
  if (symbol == kCasInvalid) return kCasInvalid;
  for (int degree = poly.degree; degree >= 0; --degree) {
    if (poly.coeff[degree].numerator == 0) continue;
    uint16_t term = casNumber(workspace, poly.coeff[degree]);
    if (degree == 1) {
      term = casMul(workspace, term, symbol);
    } else if (degree > 1) {
      const uint16_t power = casPow(workspace, symbol, casInt(workspace, degree));
      term = casMul(workspace, term, power);
    }
    if (term == kCasInvalid) return kCasInvalid;
    result = result == kCasInvalid ? term : casAdd(workspace, result, term);
    if (result == kCasInvalid) return kCasInvalid;
  }
  if (result == kCasInvalid) result = casInt(workspace, 0);
  return result;
}

bool polyDivideLinear(const CasPoly& poly, const RationalNumber& root, CasPoly& quotient, RationalNumber& remainder) {
  if (poly.degree <= 0) return false;
  quotient = CasPoly{};
  quotient.degree = poly.degree - 1;
  RationalNumber carry = poly.coeff[poly.degree];
  quotient.coeff[poly.degree - 1] = carry;
  for (int i = poly.degree - 1; i >= 1; --i) {
    RationalNumber product;
    if (!rationalMul(carry, root, product)) return false;
    RationalNumber sum;
    if (!rationalAdd(poly.coeff[i], product, sum)) return false;
    carry = sum;
    quotient.coeff[i - 1] = carry;
  }
  RationalNumber product;
  if (!rationalMul(carry, root, product)) return false;
  if (!rationalAdd(poly.coeff[0], product, remainder)) return false;
  return true;
}

int64_t casGcd(int64_t a, int64_t b) {
  if (a < 0) a = -a;
  if (b < 0) b = -b;
  while (b != 0) {
    const int64_t t = a % b;
    a = b;
    b = t;
  }
  return a;
}

void casDivisors(const int64_t value, int64_t* out, int& count, const int capacity) {
  count = 0;
  const int64_t n = value < 0 ? -value : value;
  if (n == 0) return;
  for (int64_t d = 1; d * d <= n && count < capacity - 1; ++d) {
    if ((n % d) != 0) continue;
    out[count++] = d;
    if (d != n / d && count < capacity) out[count++] = n / d;
  }
}

uint16_t integrateNode(const CasWorkspace& source, const uint16_t node, const char* variable, CasWorkspace& target,
                       bool& supported);

uint16_t integrateFunc(const CasWorkspace& source, const uint16_t node, const char* variable, CasWorkspace& target,
                       bool& supported) {
  const CasNode& current = source.nodes[node];
  CasPoly innerPoly;
  if (!casNodeToPoly(source, current.a, variable, innerPoly) || innerPoly.degree != 1) {
    supported = false;
    return kCasInvalid;
  }
  const RationalNumber a = innerPoly.coeff[1];
  if (a.numerator == 0) {
    supported = false;
    return kCasInvalid;
  }
  const uint16_t inner = copyCas(source, current.a, target);
  if (inner == kCasInvalid) return kCasInvalid;
  const FunctionId id = static_cast<FunctionId>(current.op);
  uint16_t primitive = kCasInvalid;
  switch (id) {
    case FunctionId::Sin: {
      const uint16_t cosNode = casFunc(target, FunctionId::Cos, inner);
      primitive = casMul(target, casInt(target, -1), cosNode);
      break;
    }
    case FunctionId::Cos:
      primitive = casFunc(target, FunctionId::Sin, inner);
      break;
    case FunctionId::Exp:
      primitive = casFunc(target, FunctionId::Exp, inner);
      break;
    case FunctionId::Sinh:
      primitive = casFunc(target, FunctionId::Cosh, inner);
      break;
    case FunctionId::Cosh:
      primitive = casFunc(target, FunctionId::Sinh, inner);
      break;
    case FunctionId::Tan: {
      const uint16_t cosNode = casFunc(target, FunctionId::Cos, inner);
      const uint16_t logNode = casFunc(target, FunctionId::Ln, cosNode);
      primitive = casMul(target, casInt(target, -1), logNode);
      break;
    }
    case FunctionId::Ln: {
      const uint16_t logNode = casFunc(target, FunctionId::Ln, inner);
      const uint16_t product = casMul(target, inner, logNode);
      primitive = casAdd(target, product, casMul(target, casInt(target, -1), inner));
      break;
    }
    case FunctionId::Sqrt: {
      RationalNumber threeHalves{3, 2};
      const uint16_t powerNode = casPow(target, inner, casNumber(target, threeHalves));
      const RationalNumber twoThirds{2, 3};
      primitive = casMul(target, casNumber(target, twoThirds), powerNode);
      break;
    }
    default:
      supported = false;
      return kCasInvalid;
  }
  if (primitive == kCasInvalid) return kCasInvalid;
  RationalNumber inverseA;
  if (!rationalDiv(RationalNumber{1, 1}, a, inverseA)) {
    supported = false;
    return kCasInvalid;
  }
  return casMul(target, casNumber(target, inverseA), primitive);
}

uint16_t integrateNode(const CasWorkspace& source, const uint16_t node, const char* variable, CasWorkspace& target,
                       bool& supported) {
  if (node == kCasInvalid || node >= source.count) {
    supported = false;
    return kCasInvalid;
  }
  if (!casDependsOn(source, node, variable)) {
    const uint16_t copied = copyCas(source, node, target);
    const uint16_t symbol = casSymbol(target, variable, static_cast<int>(std::strlen(variable)));
    return casMul(target, copied, symbol);
  }
  const CasNode& current = source.nodes[node];
  // Polynomials integrate directly.
  CasPoly polynomial;
  if (casNodeToPoly(source, node, variable, polynomial)) {
    CasPoly integrated;
    integrated.degree = polynomial.degree + 1;
    if (integrated.degree > kMaxCasPolyDegree) {
      supported = false;
      return kCasInvalid;
    }
    integrated.coeff[0] = RationalNumber{0, 1};
    for (int i = 0; i <= polynomial.degree; ++i) {
      RationalNumber divisor{static_cast<int64_t>(i + 1), 1};
      RationalNumber coefficient;
      if (!rationalDiv(polynomial.coeff[i], divisor, coefficient)) {
        supported = false;
        return kCasInvalid;
      }
      integrated.coeff[i + 1] = coefficient;
    }
    return polyToCas(target, integrated, variable);
  }
  if (current.kind == CasKind::Add) {
    const uint16_t left = integrateNode(source, current.a, variable, target, supported);
    if (!supported) return kCasInvalid;
    const uint16_t right = integrateNode(source, current.b, variable, target, supported);
    if (!supported) return kCasInvalid;
    return casAdd(target, left, right);
  }
  if (current.kind == CasKind::Func) {
    return integrateFunc(source, node, variable, target, supported);
  }
  if (current.kind == CasKind::Pow) {
    CasPoly base;
    CasPoly exponent;
    if (casNodeToPoly(source, current.a, variable, base) && casNodeToPoly(source, current.b, variable, exponent) &&
        exponent.degree == 0 && base.degree == 1) {
      const RationalNumber a = base.coeff[1];
      if (a.numerator == 0) {
        supported = false;
        return kCasInvalid;
      }
      const RationalNumber n = exponent.coeff[0];
      if (n.denominator == 1 && n.numerator == -1) {
        const uint16_t inner = copyCas(source, current.a, target);
        const uint16_t logNode = casFunc(target, FunctionId::Ln, inner);
        RationalNumber inverseA;
        if (!rationalDiv(RationalNumber{1, 1}, a, inverseA)) {
          supported = false;
          return kCasInvalid;
        }
        return casMul(target, casNumber(target, inverseA), logNode);
      }
      RationalNumber nextExponent;
      RationalNumber one{1, 1};
      if (!rationalAdd(n, one, nextExponent) || nextExponent.numerator == 0) {
        supported = false;
        return kCasInvalid;
      }
      RationalNumber denominator;
      if (!rationalMul(a, nextExponent, denominator)) {
        supported = false;
        return kCasInvalid;
      }
      RationalNumber inverse;
      if (!rationalDiv(one, denominator, inverse)) {
        supported = false;
        return kCasInvalid;
      }
      const uint16_t inner = copyCas(source, current.a, target);
      const uint16_t powerNode = casPow(target, inner, casNumber(target, nextExponent));
      return casMul(target, casNumber(target, inverse), powerNode);
    }
    // Quadratic reciprocal and square-root reciprocal forms.
    CasPoly basePoly;
    CasPoly exponentPoly;
    if (casNodeToPoly(source, current.a, variable, basePoly) &&
        casNodeToPoly(source, current.b, variable, exponentPoly) && exponentPoly.degree == 0 && basePoly.degree == 2 &&
        basePoly.coeff[1].numerator == 0) {
      const RationalNumber exp = exponentPoly.coeff[0];
      if (exp.denominator == 1 && exp.numerator == -1) {
        const uint16_t varSymbol = casSymbol(target, variable, static_cast<int>(std::strlen(variable)));
        const RationalNumber a = basePoly.coeff[2];
        const RationalNumber c = basePoly.coeff[0];
        if (a.numerator == 1 && a.denominator == 1 && c.numerator == 1 && c.denominator == 1) {
          return casFunc(target, FunctionId::Atan, varSymbol);
        }
        if (a.numerator == -1 && a.denominator == 1 && c.numerator == 1 && c.denominator == 1) {
          return casFunc(target, FunctionId::Atanh, varSymbol);
        }
      }
    }
    if (current.a != kCasInvalid && current.b != kCasInvalid) {
      const RationalNumber* expValue = numberValue(source, current.b);
      const CasNode& baseNode = source.nodes[current.a];
      if (expValue != nullptr && expValue->denominator == 1 && expValue->numerator == -1 &&
          baseNode.kind == CasKind::Func && baseNode.op == static_cast<uint8_t>(FunctionId::Sqrt)) {
        CasPoly inside;
        if (casNodeToPoly(source, baseNode.a, variable, inside) && inside.degree == 2 &&
            inside.coeff[1].numerator == 0 && inside.coeff[2].numerator == -1 && inside.coeff[2].denominator == 1 &&
            inside.coeff[0].numerator == 1 && inside.coeff[0].denominator == 1) {
          const uint16_t varSymbol = casSymbol(target, variable, static_cast<int>(std::strlen(variable)));
          return casFunc(target, FunctionId::Asin, varSymbol);
        }
      }
    }
    supported = false;
    return kCasInvalid;
  }
  if (current.kind == CasKind::Mul) {
    uint16_t factors[32] = {};
    int factorCount = 0;
    bool overflow = false;
    flattenMul(source, node, factors, factorCount, overflow);
    if (overflow) {
      supported = false;
      return kCasInvalid;
    }
    uint16_t constantFactors = kCasInvalid;
    uint16_t dependentCount = 0;
    uint16_t dependentFactor = kCasInvalid;
    for (int i = 0; i < factorCount; ++i) {
      if (!casDependsOn(source, factors[i], variable)) {
        const uint16_t copied = copyCas(source, factors[i], target);
        constantFactors = constantFactors == kCasInvalid ? copied : casMul(target, constantFactors, copied);
      } else {
        ++dependentCount;
        dependentFactor = factors[i];
      }
    }
    if (dependentCount == 1) {
      const uint16_t integrated = integrateNode(source, dependentFactor, variable, target, supported);
      if (!supported) return kCasInvalid;
      if (constantFactors == kCasInvalid) return integrated;
      return casMul(target, constantFactors, integrated);
    }
  }
  supported = false;
  return kCasInvalid;
}

uint16_t derivativeNode(const CasWorkspace& source, const uint16_t node, const char* variable, CasWorkspace& target,
                        bool& supported) {
  if (node == kCasInvalid || node >= source.count) {
    supported = false;
    return kCasInvalid;
  }
  if (!casDependsOn(source, node, variable)) return casInt(target, 0);
  const CasNode& current = source.nodes[node];
  switch (current.kind) {
    case CasKind::Symbol: {
      int length = 0;
      const char* name = casName(source, node, length);
      const bool matches = name != nullptr && static_cast<int>(std::strlen(variable)) == length &&
                           std::memcmp(name, variable, static_cast<size_t>(length)) == 0;
      return casInt(target, matches ? 1 : 0);
    }
    case CasKind::Add: {
      const uint16_t left = derivativeNode(source, current.a, variable, target, supported);
      if (!supported) return kCasInvalid;
      const uint16_t right = derivativeNode(source, current.b, variable, target, supported);
      if (!supported) return kCasInvalid;
      return casAdd(target, left, right);
    }
    case CasKind::Mul: {
      const uint16_t u = copyCas(source, current.a, target);
      const uint16_t v = copyCas(source, current.b, target);
      const uint16_t du = derivativeNode(source, current.a, variable, target, supported);
      if (!supported) return kCasInvalid;
      const uint16_t dv = derivativeNode(source, current.b, variable, target, supported);
      if (!supported) return kCasInvalid;
      const uint16_t first = casMul(target, du, v);
      const uint16_t second = casMul(target, u, dv);
      return casAdd(target, first, second);
    }
    case CasKind::Pow: {
      const RationalNumber* expValue = numberValue(source, current.b);
      if (expValue == nullptr) {
        supported = false;
        return kCasInvalid;
      }
      const uint16_t base = copyCas(source, current.a, target);
      const uint16_t du = derivativeNode(source, current.a, variable, target, supported);
      if (!supported) return kCasInvalid;
      RationalNumber reducedExp;
      RationalNumber one{1, 1};
      if (!rationalSub(*expValue, one, reducedExp)) {
        supported = false;
        return kCasInvalid;
      }
      const uint16_t reducedPower = casPow(target, base, casNumber(target, reducedExp));
      const uint16_t coeffPower = casMul(target, casNumber(target, *expValue), reducedPower);
      return casMul(target, coeffPower, du);
    }
    case CasKind::Func: {
      const uint16_t inner = copyCas(source, current.a, target);
      const uint16_t du = derivativeNode(source, current.a, variable, target, supported);
      if (!supported) return kCasInvalid;
      const FunctionId id = static_cast<FunctionId>(current.op);
      uint16_t outer = kCasInvalid;
      switch (id) {
        case FunctionId::Sin:
          outer = casFunc(target, FunctionId::Cos, inner);
          break;
        case FunctionId::Cos:
          outer = casMul(target, casInt(target, -1), casFunc(target, FunctionId::Sin, inner));
          break;
        case FunctionId::Tan: {
          const uint16_t cosNode = casFunc(target, FunctionId::Cos, inner);
          const uint16_t cosSquared = casPow(target, cosNode, casInt(target, 2));
          outer = casPow(target, cosSquared, casInt(target, -1));
          break;
        }
        case FunctionId::Exp:
          outer = casFunc(target, FunctionId::Exp, inner);
          break;
        case FunctionId::Ln:
          outer = casPow(target, inner, casInt(target, -1));
          break;
        case FunctionId::Sqrt: {
          const uint16_t root = casFunc(target, FunctionId::Sqrt, inner);
          const uint16_t twoRoot = casMul(target, casInt(target, 2), root);
          outer = casPow(target, twoRoot, casInt(target, -1));
          break;
        }
        case FunctionId::Sinh:
          outer = casFunc(target, FunctionId::Cosh, inner);
          break;
        case FunctionId::Cosh:
          outer = casFunc(target, FunctionId::Sinh, inner);
          break;
        case FunctionId::Asin: {
          const uint16_t squared = casPow(target, inner, casInt(target, 2));
          const uint16_t oneMinus = casAdd(target, casInt(target, 1), casMul(target, casInt(target, -1), squared));
          outer = casPow(target, casFunc(target, FunctionId::Sqrt, oneMinus), casInt(target, -1));
          break;
        }
        case FunctionId::Acos: {
          const uint16_t squared = casPow(target, inner, casInt(target, 2));
          const uint16_t oneMinus = casAdd(target, casInt(target, 1), casMul(target, casInt(target, -1), squared));
          const uint16_t negative =
              casMul(target, casInt(target, -1),
                     casPow(target, casFunc(target, FunctionId::Sqrt, oneMinus), casInt(target, -1)));
          outer = negative;
          break;
        }
        case FunctionId::Atan: {
          const uint16_t squared = casPow(target, inner, casInt(target, 2));
          const uint16_t denominator = casAdd(target, casInt(target, 1), squared);
          outer = casPow(target, denominator, casInt(target, -1));
          break;
        }
        case FunctionId::Log10:
        case FunctionId::Log2: {
          const uint16_t base = casInt(target, id == FunctionId::Log10 ? 10 : 2);
          const uint16_t lnBase = casFunc(target, FunctionId::Ln, base);
          const uint16_t denominator = casMul(target, inner, lnBase);
          outer = casPow(target, denominator, casInt(target, -1));
          break;
        }
        case FunctionId::LogB:
          supported = false;
          return kCasInvalid;
        case FunctionId::Tanh: {
          const uint16_t squared = casPow(target, casFunc(target, FunctionId::Tanh, inner), casInt(target, 2));
          outer = casAdd(target, casInt(target, 1), casMul(target, casInt(target, -1), squared));
          break;
        }
        case FunctionId::Sec: {
          const uint16_t secNode = casFunc(target, FunctionId::Sec, inner);
          const uint16_t tanNode = casFunc(target, FunctionId::Tan, inner);
          outer = casMul(target, secNode, tanNode);
          break;
        }
        case FunctionId::Csc: {
          const uint16_t cscNode = casFunc(target, FunctionId::Csc, inner);
          const uint16_t cotNode = casFunc(target, FunctionId::Cot, inner);
          outer = casMul(target, casInt(target, -1), casMul(target, cscNode, cotNode));
          break;
        }
        case FunctionId::Cot: {
          const uint16_t cscNode = casFunc(target, FunctionId::Csc, inner);
          const uint16_t cscSquared = casPow(target, cscNode, casInt(target, 2));
          outer = casMul(target, casInt(target, -1), cscSquared);
          break;
        }
        case FunctionId::Cbrt: {
          const uint16_t root = casFunc(target, FunctionId::Cbrt, inner);
          const uint16_t rootSquared = casPow(target, root, casInt(target, 2));
          const uint16_t denominator = casMul(target, casInt(target, 3), rootSquared);
          outer = casPow(target, denominator, casInt(target, -1));
          break;
        }
        case FunctionId::Asinh: {
          const uint16_t squared = casPow(target, inner, casInt(target, 2));
          const uint16_t plusOne = casAdd(target, squared, casInt(target, 1));
          outer = casPow(target, casFunc(target, FunctionId::Sqrt, plusOne), casInt(target, -1));
          break;
        }
        case FunctionId::Acosh: {
          const uint16_t squared = casPow(target, inner, casInt(target, 2));
          const uint16_t minusOne = casAdd(target, squared, casInt(target, -1));
          outer = casPow(target, casFunc(target, FunctionId::Sqrt, minusOne), casInt(target, -1));
          break;
        }
        case FunctionId::Atanh: {
          const uint16_t squared = casPow(target, inner, casInt(target, 2));
          const uint16_t denominator = casAdd(target, casInt(target, 1), casMul(target, casInt(target, -1), squared));
          outer = casPow(target, denominator, casInt(target, -1));
          break;
        }
        default:
          supported = false;
          return kCasInvalid;
      }
      if (outer == kCasInvalid) return kCasInvalid;
      return casMul(target, outer, du);
    }
    default:
      supported = false;
      return kCasInvalid;
  }
}

bool collectFirstSymbol(const CasWorkspace& workspace, const uint16_t node, char* out, const int capacity) {
  if (node == kCasInvalid || node >= workspace.count) return false;
  const CasNode& current = workspace.nodes[node];
  if (current.kind == CasKind::Symbol) {
    int length = 0;
    const char* name = casName(workspace, node, length);
    if (name == nullptr || length <= 0 || length >= capacity) return false;
    std::memcpy(out, name, static_cast<size_t>(length));
    out[length] = '\0';
    return true;
  }
  if (current.kind == CasKind::Func) return collectFirstSymbol(workspace, current.a, out, capacity);
  if (current.kind == CasKind::Pow || current.kind == CasKind::Add || current.kind == CasKind::Mul) {
    return collectFirstSymbol(workspace, current.a, out, capacity) ||
           collectFirstSymbol(workspace, current.b, out, capacity);
  }
  return false;
}

void trimCasPoly(CasPoly& poly) {
  while (poly.degree > 0 && poly.coeff[poly.degree].numerator == 0) --poly.degree;
}

bool rationalPolyDivide(const CasPoly& numerator, const CasPoly& denominator, CasPoly& quotient, CasPoly& remainder) {
  if (denominator.degree < 0 || denominator.coeff[denominator.degree].numerator == 0) return false;
  remainder = numerator;
  trimCasPoly(remainder);
  quotient = CasPoly{};
  if (remainder.degree < denominator.degree) return true;
  quotient.degree = remainder.degree - denominator.degree;
  int guard = 0;
  while (remainder.degree >= denominator.degree && remainder.coeff[remainder.degree].numerator != 0 &&
         guard++ < kMaxCasPolyDegree * 2 + 4) {
    const int shift = remainder.degree - denominator.degree;
    RationalNumber factor;
    if (!rationalDiv(remainder.coeff[remainder.degree], denominator.coeff[denominator.degree], factor)) return false;
    RationalNumber sum;
    if (!rationalAdd(quotient.coeff[shift], factor, sum)) return false;
    quotient.coeff[shift] = sum;
    for (int i = 0; i <= denominator.degree; ++i) {
      RationalNumber product;
      if (!rationalMul(factor, denominator.coeff[i], product)) return false;
      RationalNumber difference;
      if (!rationalSub(remainder.coeff[i + shift], product, difference)) return false;
      remainder.coeff[i + shift] = difference;
    }
    trimCasPoly(remainder);
  }
  trimCasPoly(quotient);
  return true;
}

bool tryCancelRational(CasWorkspace& workspace, const uint16_t root, uint16_t& out) {
  if (root == kCasInvalid || root >= workspace.count) return false;
  uint16_t factors[64] = {};
  int factorCount = 0;
  bool overflow = false;
  flattenMul(workspace, root, factors, factorCount, overflow);
  if (overflow || factorCount <= 0) return false;
  uint16_t numerator = casInt(workspace, 1);
  uint16_t denominator = casInt(workspace, 1);
  bool hasDenominator = false;
  for (int i = 0; i < factorCount; ++i) {
    const uint16_t factor = factors[i];
    const CasNode& node = workspace.nodes[factor];
    const RationalNumber* exponent = node.kind == CasKind::Pow ? numberValue(workspace, node.b) : nullptr;
    if (exponent != nullptr && exponent->numerator < 0) {
      RationalNumber positive = *exponent;
      positive.numerator = -positive.numerator;
      uint16_t denFactor = node.a;
      if (!(positive.numerator == 1 && positive.denominator == 1)) {
        denFactor = casPow(workspace, node.a, casNumber(workspace, positive));
      }
      denominator = casMul(workspace, denominator, denFactor);
      if (denominator == kCasInvalid) return false;
      hasDenominator = true;
    } else {
      numerator = casMul(workspace, numerator, factor);
      if (numerator == kCasInvalid) return false;
    }
  }
  if (!hasDenominator) return false;
  char variable[32] = {};
  if (!collectFirstSymbol(workspace, numerator, variable, sizeof(variable)) &&
      !collectFirstSymbol(workspace, denominator, variable, sizeof(variable))) {
    return false;
  }
  CasPoly numPoly;
  CasPoly denPoly;
  if (!casNodeToPoly(workspace, numerator, variable, numPoly) ||
      !casNodeToPoly(workspace, denominator, variable, denPoly)) {
    return false;
  }
  trimCasPoly(denPoly);
  if (denPoly.degree <= 0) return false;
  CasPoly quotient;
  CasPoly remainder;
  if (!rationalPolyDivide(numPoly, denPoly, quotient, remainder)) return false;
  for (int i = 0; i <= remainder.degree; ++i) {
    if (remainder.coeff[i].numerator != 0) return false;
  }
  const uint16_t result = polyToCas(workspace, quotient, variable);
  if (result == kCasInvalid) return false;
  out = result;
  return true;
}

bool casSubstitute(const CasWorkspace& source, const uint16_t node, const char* variable, const RationalNumber& point,
                   CasWorkspace& target, uint16_t& out) {
  if (node == kCasInvalid || node >= source.count) return false;
  const CasNode& current = source.nodes[node];
  switch (current.kind) {
    case CasKind::Number:
      out = node;
      return true;
    case CasKind::Symbol: {
      int length = 0;
      const char* name = casName(source, node, length);
      if (name != nullptr && static_cast<int>(std::strlen(variable)) == length &&
          std::memcmp(name, variable, static_cast<size_t>(length)) == 0) {
        out = casNumber(target, point);
        return out != kCasInvalid;
      }
      out = node;
      return true;
    }
    case CasKind::Add:
    case CasKind::Mul:
    case CasKind::Pow: {
      uint16_t a = kCasInvalid;
      uint16_t b = kCasInvalid;
      if (!casSubstitute(source, current.a, variable, point, target, a) ||
          !casSubstitute(source, current.b, variable, point, target, b)) {
        return false;
      }
      if (current.kind == CasKind::Add) out = casAdd(target, a, b);
      if (current.kind == CasKind::Mul) out = casMul(target, a, b);
      if (current.kind == CasKind::Pow) out = casPow(target, a, b);
      return out != kCasInvalid;
    }
    case CasKind::Func: {
      uint16_t a = kCasInvalid;
      if (!casSubstitute(source, current.a, variable, point, target, a)) return false;
      out = casFunc(target, static_cast<FunctionId>(current.op), a);
      return out != kCasInvalid;
    }
    default:
      return false;
  }
}

bool casEvaluateRational(const CasWorkspace& workspace, const uint16_t node, RationalNumber& out) {
  if (node == kCasInvalid || node >= workspace.count) return false;
  const CasNode& current = workspace.nodes[node];
  switch (current.kind) {
    case CasKind::Number:
      out = current.rational;
      return true;
    case CasKind::Add:
    case CasKind::Mul: {
      RationalNumber a;
      RationalNumber b;
      if (!casEvaluateRational(workspace, current.a, a) || !casEvaluateRational(workspace, current.b, b)) return false;
      return current.kind == CasKind::Add ? rationalAdd(a, b, out) : rationalMul(a, b, out);
    }
    case CasKind::Pow: {
      RationalNumber base;
      RationalNumber exponent;
      if (!casEvaluateRational(workspace, current.a, base) || !casEvaluateRational(workspace, current.b, exponent)) {
        return false;
      }
      if (exponent.denominator != 1) return false;
      CalcError error = CalcError::None;
      return rationalPow(base, exponent.numerator, out, error);
    }
    default:
      return false;
  }
}

bool splitCasQuotient(CasWorkspace& workspace, const uint16_t root, uint16_t& numerator, uint16_t& denominator,
                      bool& hasDenominator) {
  uint16_t factors[64] = {};
  int factorCount = 0;
  bool overflow = false;
  flattenMul(workspace, root, factors, factorCount, overflow);
  if (overflow || factorCount <= 0) return false;
  numerator = casInt(workspace, 1);
  denominator = casInt(workspace, 1);
  hasDenominator = false;
  for (int i = 0; i < factorCount; ++i) {
    const uint16_t factor = factors[i];
    const CasNode& node = workspace.nodes[factor];
    const RationalNumber* exponent = node.kind == CasKind::Pow ? numberValue(workspace, node.b) : nullptr;
    if (exponent != nullptr && exponent->numerator < 0) {
      RationalNumber positive = *exponent;
      positive.numerator = -positive.numerator;
      uint16_t denFactor = node.a;
      if (!(positive.numerator == 1 && positive.denominator == 1)) {
        denFactor = casPow(workspace, node.a, casNumber(workspace, positive));
        if (denFactor == kCasInvalid) return false;
      }
      denominator = casMul(workspace, denominator, denFactor);
      if (denominator == kCasInvalid) return false;
      hasDenominator = true;
    } else {
      numerator = casMul(workspace, numerator, factor);
      if (numerator == kCasInvalid) return false;
    }
  }
  return true;
}

bool casLimitInternal(CasWorkspace& workspace, const uint16_t root, const char* variable, const RationalNumber& point,
                      bool& resolved, bool& exists, RationalNumber& result) {
  resolved = false;
  exists = false;
  uint16_t numerator = kCasInvalid;
  uint16_t denominator = kCasInvalid;
  bool hasDenominator = false;
  if (!splitCasQuotient(workspace, root, numerator, denominator, hasDenominator)) return false;
  uint16_t num = numerator;
  uint16_t den = denominator;
  for (int step = 0; step < 6; ++step) {
    uint16_t numSub = kCasInvalid;
    uint16_t denSub = kCasInvalid;
    if (!casSubstitute(workspace, num, variable, point, workspace, numSub) ||
        !casSubstitute(workspace, den, variable, point, workspace, denSub)) {
      return false;
    }
    RationalNumber numValue;
    RationalNumber denValue;
    const bool numOk = casEvaluateRational(workspace, numSub, numValue);
    const bool denOk = casEvaluateRational(workspace, denSub, denValue);
    if (!denOk) return false;
    if (denValue.numerator != 0) {
      if (!numOk) return false;
      resolved = true;
      exists = rationalDiv(numValue, denValue, result);
      return resolved && exists;
    }
    if (numOk && numValue.numerator != 0) {
      resolved = true;
      exists = false;
      return true;
    }
    if (!numOk) return false;
    bool numDerivativeOk = true;
    bool denDerivativeOk = true;
    const uint16_t numDerivative = derivativeNode(workspace, num, variable, workspace, numDerivativeOk);
    const uint16_t denDerivative = derivativeNode(workspace, den, variable, workspace, denDerivativeOk);
    if (!numDerivativeOk || !denDerivativeOk || numDerivative == kCasInvalid || denDerivative == kCasInvalid) {
      return false;
    }
    const uint16_t simplifiedNum = simplifyNode(workspace, numDerivative, workspace);
    const uint16_t simplifiedDen = simplifyNode(workspace, denDerivative, workspace);
    num = simplifiedNum != kCasInvalid ? simplifiedNum : numDerivative;
    den = simplifiedDen != kCasInvalid ? simplifiedDen : denDerivative;
  }
  return false;
}

uint16_t factorNode(const CasWorkspace& source, const uint16_t node, CasWorkspace& target, bool& ok) {
  ok = true;
  char variable[32] = {};
  if (!collectFirstSymbol(source, node, variable, sizeof(variable))) {
    return simplifyNode(source, node, target);
  }
  CasPoly poly;
  if (!casNodeToPoly(source, node, variable, poly) || poly.degree <= 0) {
    return simplifyNode(source, node, target);
  }
  if (poly.degree == 1) return simplifyNode(source, node, target);
  bool anyFactor = false;
  uint16_t factorization = kCasInvalid;
  const uint16_t variableNode = casSymbol(target, variable, static_cast<int>(std::strlen(variable)));
  if (variableNode == kCasInvalid) {
    ok = false;
    return kCasInvalid;
  }
  int divisorCount = 0;
  while (poly.degree > 1 && poly.coeff[0].numerator == 0) {
    const uint16_t factor = variableNode;
    factorization = factorization == kCasInvalid ? factor : casMul(target, factorization, factor);
    CasPoly quotient;
    quotient.degree = poly.degree - 1;
    for (int i = 1; i <= poly.degree; ++i) quotient.coeff[i - 1] = poly.coeff[i];
    poly = quotient;
    anyFactor = true;
    (void)divisorCount;
  }
  if (poly.degree > 1) {
    // Clear denominators so rational root theorem applies.
    int64_t lcm = 1;
    bool integerCoeffs = true;
    for (int i = 0; i <= poly.degree; ++i) {
      const int64_t d = poly.coeff[i].denominator;
      if (d <= 0) {
        integerCoeffs = false;
        break;
      }
      const int64_t g = casGcd(lcm, d);
      if (lcm > 900000000000000000LL / (d / g)) {
        integerCoeffs = false;
        break;
      }
      lcm = (lcm / g) * d;
    }
    int64_t coeffs[kMaxCasPolyDegree + 1] = {};
    if (integerCoeffs) {
      for (int i = 0; i <= poly.degree; ++i) {
        const int64_t scaledNumerator = poly.coeff[i].numerator * (lcm / poly.coeff[i].denominator);
        coeffs[i] = scaledNumerator;
      }
      int64_t pDivisors[128] = {};
      int64_t qDivisors[128] = {};
      int pCount = 0;
      int qCount = 0;
      casDivisors(coeffs[0], pDivisors, pCount, 128);
      casDivisors(coeffs[poly.degree], qDivisors, qCount, 128);
      for (int pi = 0; pi < pCount && poly.degree > 1; ++pi) {
        for (int qi = 0; qi < qCount && poly.degree > 1; ++qi) {
          for (int signIndex = 0; signIndex < 2 && poly.degree > 1; ++signIndex) {
            RationalNumber candidate{signIndex == 0 ? pDivisors[pi] : -pDivisors[pi], qDivisors[qi]};
            bool overflow = false;
            candidate = normalizeRational(candidate.numerator, candidate.denominator, overflow);
            if (overflow) continue;
            CasPoly quotient;
            RationalNumber remainder;
            if (!polyDivideLinear(poly, candidate, quotient, remainder)) continue;
            if (remainder.numerator != 0) continue;
            // Found a linear factor (x - candidate).
            const uint16_t linear = casAdd(
                target, variableNode, casNumber(target, RationalNumber{-candidate.numerator, candidate.denominator}));
            factorization = factorization == kCasInvalid ? linear : casMul(target, factorization, linear);
            poly = quotient;
            anyFactor = true;
            // Restart divisor search for the reduced polynomial on the next outer iteration.
            pi = pCount;
            break;
          }
        }
      }
      // Repeat factoring loop while progress is made (simplified bounded passes).
      for (int pass = 0; pass < kMaxCasPolyDegree && poly.degree > 1; ++pass) {
        bool foundPass = false;
        for (int pi = 0; pi < pCount && !foundPass; ++pi) {
          for (int qi = 0; qi < qCount && !foundPass; ++qi) {
            for (int signIndex = 0; signIndex < 2 && !foundPass; ++signIndex) {
              RationalNumber candidate{signIndex == 0 ? pDivisors[pi] : -pDivisors[pi], qDivisors[qi]};
              bool overflow = false;
              candidate = normalizeRational(candidate.numerator, candidate.denominator, overflow);
              if (overflow) continue;
              CasPoly quotient;
              RationalNumber remainder;
              if (!polyDivideLinear(poly, candidate, quotient, remainder) || remainder.numerator != 0) continue;
              const uint16_t linear = casAdd(
                  target, variableNode, casNumber(target, RationalNumber{-candidate.numerator, candidate.denominator}));
              factorization = factorization == kCasInvalid ? linear : casMul(target, factorization, linear);
              poly = quotient;
              anyFactor = true;
              foundPass = true;
            }
          }
        }
        if (!foundPass) break;
      }
    }
  }
  uint16_t remaining = polyToCas(target, poly, variable);
  if (remaining == kCasInvalid) {
    ok = false;
    return kCasInvalid;
  }
  if (!anyFactor) return remaining;
  if (!isNumberEqual(target, remaining, 1)) factorization = casMul(target, factorization, remaining);
  return factorization;
}

void writeCas(const CasWorkspace& workspace, const uint16_t node, char* out, const size_t size, size_t& used,
              const int parentPrecedence, const NumberFormatSettings& settings);

bool isNegativeNode(const CasWorkspace& workspace, const uint16_t node) {
  if (node == kCasInvalid || node >= workspace.count) return false;
  const CasNode& current = workspace.nodes[node];
  if (current.kind == CasKind::Number) return current.rational.numerator < 0;
  if (current.kind == CasKind::Mul) {
    const RationalNumber* na = numberValue(workspace, current.a);
    const RationalNumber* nb = numberValue(workspace, current.b);
    if (na != nullptr) return na->numerator < 0;
    if (nb != nullptr) return nb->numerator < 0;
  }
  return false;
}

void appendText(char* out, const size_t size, size_t& used, const char* text) {
  if (out == nullptr || text == nullptr || used >= size) return;
  const size_t length = std::strlen(text);
  const size_t room = size - 1 - used;
  const size_t count = length < room ? length : room;
  std::memcpy(out + used, text, count);
  used += count;
  out[used] = '\0';
}

void writeCasMagnitude(const CasWorkspace& workspace, const uint16_t node, char* out, const size_t size, size_t& used,
                       const NumberFormatSettings& settings) {
  const CasNode& current = workspace.nodes[node];
  if (current.kind == CasKind::Number) {
    RationalNumber positive = current.rational;
    if (positive.numerator < 0) positive.numerator = -positive.numerator;
    char buffer[64];
    NumberFormatSettings fractionSettings = settings;
    fractionSettings.mode = NumberFormatMode::Fraction;
    if (formatRational(positive, buffer, sizeof(buffer), fractionSettings) > 0) appendText(out, size, used, buffer);
    return;
  }
  if (current.kind == CasKind::Mul) {
    const RationalNumber* na = numberValue(workspace, current.a);
    if (na != nullptr && na->numerator < 0) {
      RationalNumber positive = *na;
      positive.numerator = -positive.numerator;
      char buffer[64];
      NumberFormatSettings fractionSettings = settings;
      fractionSettings.mode = NumberFormatMode::Fraction;
      if (formatRational(positive, buffer, sizeof(buffer), fractionSettings) > 0) {
        appendText(out, size, used, buffer);
        if (!isNumberEqual(workspace, current.a, -1)) {
          appendText(out, size, used, "*");
          writeCas(workspace, current.b, out, size, used, 2, settings);
        } else {
          writeCas(workspace, current.b, out, size, used, 2, settings);
        }
        return;
      }
    }
  }
  writeCas(workspace, node, out, size, used, 1, settings);
}

void writeCas(const CasWorkspace& workspace, const uint16_t node, char* out, const size_t size, size_t& used,
              const int parentPrecedence, const NumberFormatSettings& settings) {
  if (node == kCasInvalid || node >= workspace.count || used >= size) return;
  const CasNode& current = workspace.nodes[node];
  switch (current.kind) {
    case CasKind::Number: {
      char buffer[64];
      NumberFormatSettings fractionSettings = settings;
      fractionSettings.mode = NumberFormatMode::Fraction;
      if (formatRational(current.rational, buffer, sizeof(buffer), fractionSettings) > 0) {
        appendText(out, size, used, buffer);
      }
      return;
    }
    case CasKind::Symbol: {
      int length = 0;
      const char* name = casName(workspace, node, length);
      if (name != nullptr && length > 0) {
        char buffer[40];
        const int copy = length < 39 ? length : 39;
        std::memcpy(buffer, name, static_cast<size_t>(copy));
        buffer[copy] = '\0';
        appendText(out, size, used, buffer);
      }
      return;
    }
    case CasKind::Add: {
      const bool wrap = parentPrecedence > 1;
      if (wrap) appendText(out, size, used, "(");
      writeCas(workspace, current.a, out, size, used, 1, settings);
      if (isNegativeNode(workspace, current.b)) {
        appendText(out, size, used, " - ");
        writeCasMagnitude(workspace, current.b, out, size, used, settings);
      } else {
        appendText(out, size, used, " + ");
        writeCas(workspace, current.b, out, size, used, 1, settings);
      }
      if (wrap) appendText(out, size, used, ")");
      return;
    }
    case CasKind::Mul: {
      const bool wrap = parentPrecedence > 2;
      if (wrap) appendText(out, size, used, "(");
      const RationalNumber* na = numberValue(workspace, current.a);
      if (na != nullptr && na->numerator == -1 && na->denominator == 1) {
        appendText(out, size, used, "-");
        writeCas(workspace, current.b, out, size, used, 2, settings);
        if (wrap) appendText(out, size, used, ")");
        return;
      }
      writeCas(workspace, current.a, out, size, used, 2, settings);
      const CasNode& right = workspace.nodes[current.b];
      if (!(right.kind == CasKind::Number && right.rational.numerator == 1 && right.rational.denominator == 1)) {
        appendText(out, size, used, "*");
        const bool wrapRight = right.kind == CasKind::Add;
        if (wrapRight) appendText(out, size, used, "(");
        writeCas(workspace, current.b, out, size, used, 2, settings);
        if (wrapRight) appendText(out, size, used, ")");
      }
      if (wrap) appendText(out, size, used, ")");
      return;
    }
    case CasKind::Pow: {
      const bool wrap = parentPrecedence > 3;
      if (wrap) appendText(out, size, used, "(");
      const CasNode& base = workspace.nodes[current.a];
      const bool wrapBase = base.kind == CasKind::Add || base.kind == CasKind::Mul;
      if (wrapBase) appendText(out, size, used, "(");
      writeCas(workspace, current.a, out, size, used, 4, settings);
      if (wrapBase) appendText(out, size, used, ")");
      appendText(out, size, used, "^");
      const CasNode& exponent = workspace.nodes[current.b];
      const bool wrapExponent =
          exponent.kind == CasKind::Add || exponent.kind == CasKind::Mul || isNegativeNode(workspace, current.b);
      if (wrapExponent) appendText(out, size, used, "(");
      writeCas(workspace, current.b, out, size, used, 4, settings);
      if (wrapExponent) appendText(out, size, used, ")");
      if (wrap) appendText(out, size, used, ")");
      return;
    }
    case CasKind::Func: {
      const FunctionInfo* info = functionInfo(static_cast<FunctionId>(current.op));
      const char* name = info != nullptr ? info->name : "?";
      appendText(out, size, used, name);
      appendText(out, size, used, "(");
      writeCas(workspace, current.a, out, size, used, 0, settings);
      appendText(out, size, used, ")");
      return;
    }
    default:
      return;
  }
}

bool allowedCasFunction(const FunctionId id) {
  switch (id) {
    case FunctionId::Sin:
    case FunctionId::Cos:
    case FunctionId::Tan:
    case FunctionId::Asin:
    case FunctionId::Acos:
    case FunctionId::Atan:
    case FunctionId::Sinh:
    case FunctionId::Cosh:
    case FunctionId::Tanh:
    case FunctionId::Sec:
    case FunctionId::Csc:
    case FunctionId::Cot:
    case FunctionId::Asinh:
    case FunctionId::Acosh:
    case FunctionId::Atanh:
    case FunctionId::Exp:
    case FunctionId::Ln:
    case FunctionId::Log10:
    case FunctionId::Log2:
    case FunctionId::Sqrt:
    case FunctionId::Cbrt:
    case FunctionId::Abs:
      return true;
    default:
      return false;
  }
}

uint16_t astToCas(const Ast& ast, const uint8_t nodeIndex, CasWorkspace& workspace, const int depth = 0) {
  if (nodeIndex >= ast.count || depth > kMaxParseDepth) return kCasInvalid;
  const Node& node = ast.nodes[nodeIndex];
  switch (node.kind) {
    case NodeKind::Number:
      if ((node.flags & kNodeExact) != 0) return casNumber(workspace, node.data.rational);
      {
        RationalNumber fromDouble;
        if (!rationalFromDouble(node.data.number, fromDouble)) return kCasInvalid;
        return casNumber(workspace, fromDouble);
      }
    case NodeKind::Constant:
      switch (static_cast<ConstantId>(node.op)) {
        case ConstantId::Pi:
          return casSymbol(workspace, "pi", 2);
        case ConstantId::E:
          return casSymbol(workspace, "e", 1);
        case ConstantId::Tau:
          return casSymbol(workspace, "tau", 3);
        case ConstantId::ImaginaryUnit:
          return casSymbol(workspace, "i", 1);
        default:
          return kCasInvalid;
      }
    case NodeKind::Variable: {
      if (node.nameLength > 0) {
        const char* name = astName(ast, node.nameOffset, node.nameLength);
        return casSymbol(workspace, name, node.nameLength);
      }
      char encoded[8] = {};
      const int length = utf8EncodeCodepointLocal(node.symbol, encoded);
      return casSymbol(workspace, encoded, length);
    }
    case NodeKind::Unary: {
      const uint16_t child = astToCas(ast, node.a, workspace, depth + 1);
      if (child == kCasInvalid) return kCasInvalid;
      if (node.op == static_cast<uint8_t>(UnaryOp::Negate)) {
        return casMul(workspace, casInt(workspace, -1), child);
      }
      return kCasInvalid;
    }
    case NodeKind::Binary: {
      const uint16_t left = astToCas(ast, node.a, workspace, depth + 1);
      const uint16_t right = astToCas(ast, node.b, workspace, depth + 1);
      if (left == kCasInvalid || right == kCasInvalid) return kCasInvalid;
      switch (static_cast<BinaryOp>(node.op)) {
        case BinaryOp::Add:
          return casAdd(workspace, left, right);
        case BinaryOp::Subtract:
          return casAdd(workspace, left, casMul(workspace, casInt(workspace, -1), right));
        case BinaryOp::Multiply:
          return casMul(workspace, left, right);
        case BinaryOp::Divide: {
          const uint16_t inverse = casPow(workspace, right, casInt(workspace, -1));
          return casMul(workspace, left, inverse);
        }
        case BinaryOp::Power:
          return casPow(workspace, left, right);
        default:
          return kCasInvalid;
      }
    }
    case NodeKind::Call: {
      const FunctionId id = static_cast<FunctionId>(node.op);
      if (!allowedCasFunction(id)) return kCasInvalid;
      if (node.a == kNoNode || ast.nodes[node.a].next != kNoNode) return kCasInvalid;
      const uint16_t arg = astToCas(ast, node.a, workspace, depth + 1);
      return casFunc(workspace, id, arg);
    }
    default:
      return kCasInvalid;
  }
}

}  // namespace

uint16_t casFromAst(const Ast& ast, const uint8_t nodeIndex, CasWorkspace& workspace) {
  return astToCas(ast, nodeIndex, workspace);
}

int formatCas(const CasWorkspace& workspace, const uint16_t root, char* out, const size_t size) {
  NumberFormatSettings settings;
  return formatCasValue(workspace, root, out, size, settings);
}

int formatCasValue(const CasWorkspace& workspace, const uint16_t root, char* out, const size_t size,
                   const NumberFormatSettings& settings) {
  if (out == nullptr || size == 0) return 0;
  out[0] = '\0';
  size_t used = 0;
  writeCas(workspace, root, out, size, used, 0, settings);
  return static_cast<int>(used);
}

bool casSimplify(const CasWorkspace& source, const uint16_t root, CasWorkspace& target, uint16_t& out) {
  out = simplifyNode(source, root, target);
  if (out == kCasInvalid) return false;
  uint16_t cancelled = kCasInvalid;
  if (tryCancelRational(target, out, cancelled)) out = cancelled;
  return out != kCasInvalid;
}

bool casExpand(const CasWorkspace& source, const uint16_t root, CasWorkspace& target, uint16_t& out) {
  out = expandNode(source, root, target);
  return out != kCasInvalid;
}

bool casFactor(const CasWorkspace& source, const uint16_t root, CasWorkspace& target, uint16_t& out) {
  bool ok = false;
  out = factorNode(source, root, target, ok);
  return ok && out != kCasInvalid;
}

bool casDifferentiate(const CasWorkspace& source, const uint16_t root, const char* variable, CasWorkspace& target,
                      uint16_t& out) {
  bool supported = true;
  out = derivativeNode(source, root, variable, target, supported);
  if (!supported || out == kCasInvalid) return false;
  uint16_t simplified = kCasInvalid;
  if (casSimplify(target, out, target, simplified)) out = simplified;
  return true;
}

bool casIntegrate(const CasWorkspace& source, const uint16_t root, const char* variable, CasWorkspace& target,
                  uint16_t& out) {
  bool supported = true;
  out = integrateNode(source, root, variable, target, supported);
  if (!supported || out == kCasInvalid) return false;
  uint16_t simplified = kCasInvalid;
  if (casSimplify(target, out, target, simplified)) out = simplified;
  return true;
}

bool casLimitAt(CasWorkspace& workspace, const uint16_t root, const char* variable, const RationalNumber& point,
                bool& resolved, bool& exists, RationalNumber& result) {
  uint16_t simplified = kCasInvalid;
  uint16_t limitRoot = root;
  if (casSimplify(workspace, root, workspace, simplified)) limitRoot = simplified;
  return casLimitInternal(workspace, limitRoot, variable, point, resolved, exists, result);
}

bool casToPoly(const CasWorkspace& workspace, const uint16_t root, const char* variable, CasPoly& out) {
  return casNodeToPoly(workspace, root, variable, out);
}

uint16_t casFromPoly(CasWorkspace& workspace, const CasPoly& poly, const char* variable) {
  return polyToCas(workspace, poly, variable);
}

}  // namespace calc
