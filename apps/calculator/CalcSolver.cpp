#include "CalcSolver.h"

#include <cmath>
#include <cstring>
#include <limits>

#include "CalcComplex.h"
#include "CalcEval.h"
#include "CalcMatrix.h"

namespace calc {
namespace {

constexpr int kSampleCount = 512;
constexpr double kZeroTolerance = 1e-9;
constexpr double kRootTolerance = 1e-6;
constexpr double kDefaultLo = -10.0;
constexpr double kDefaultHi = 10.0;
constexpr int kMaxPolynomialDegree = kMaxSolveRoots;
constexpr double kInfinity = std::numeric_limits<double>::infinity();

enum class SampleStatus : uint8_t { Ok = 0, Undefined, Fatal };

struct VarKey {
  uint32_t symbol = 0;
  char name[kMaxNameLength + 1] = {};
  uint8_t nameLength = 0;
};

bool varKeyFromNode(const Ast& ast, const uint8_t nodeIndex, VarKey& out) {
  if (nodeIndex >= ast.count || ast.nodes[nodeIndex].kind != NodeKind::Variable) return false;
  const Node& node = ast.nodes[nodeIndex];
  out = VarKey{};
  out.symbol = node.symbol;
  out.nameLength = node.nameLength;
  if (node.nameLength > 0) {
    const char* name = astName(ast, node.nameOffset, node.nameLength);
    if (name == nullptr) return false;
    std::memcpy(out.name, name, node.nameLength);
    out.name[node.nameLength] = '\0';
  }
  return out.symbol != 0 || out.nameLength > 0;
}

bool varKeyEquals(const VarKey& a, const VarKey& b) {
  if (a.nameLength > 0 && b.nameLength > 0) {
    return a.nameLength == b.nameLength && std::memcmp(a.name, b.name, a.nameLength) == 0;
  }
  return a.symbol != 0 && a.symbol == b.symbol;
}

bool varKeyLess(const VarKey& a, const VarKey& b) {
  if (a.nameLength > 0 && b.nameLength > 0) {
    const int length = a.nameLength < b.nameLength ? a.nameLength : b.nameLength;
    const int cmp = std::memcmp(a.name, b.name, static_cast<size_t>(length));
    if (cmp != 0) return cmp < 0;
    return a.nameLength < b.nameLength;
  }
  return a.symbol < b.symbol;
}

struct Binding {
  int slot = -1;
  bool added = false;
  Value saved;
};

void bindVar(EvalContext& context, const VarKey& key, const Value& value, Binding& binding, bool& ok) {
  ok = true;
  Variable* existing = context.findVariable(key.nameLength > 0 ? key.name : nullptr, key.nameLength, key.symbol);
  if (existing != nullptr) {
    binding.slot = static_cast<int>(existing - context.variables);
    binding.added = false;
    binding.saved = existing->value;
    existing->value = value;
    return;
  }
  if (context.variableCount >= kMaxVariables) {
    ok = false;
    return;
  }
  binding.slot = context.variableCount;
  binding.added = true;
  Variable& variable = context.variables[context.variableCount++];
  variable = Variable{};
  variable.symbol = key.symbol;
  if (key.nameLength > 0) {
    std::memcpy(variable.name, key.name, key.nameLength);
    variable.name[key.nameLength] = '\0';
  }
  variable.value = value;
}

void unbindVar(EvalContext& context, const Binding& binding) {
  if (binding.slot < 0) return;
  if (binding.added) {
    if (binding.slot == context.variableCount - 1) --context.variableCount;
  } else {
    context.variables[binding.slot].value = binding.saved;
  }
}

bool evaluateAtValue(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, const VarKey& key, const double x,
                     double& out, ErrorInfo& error, SampleStatus& status) {
  Binding binding;
  bool bound = false;
  bindVar(context, key, Value::real(x), binding, bound);
  if (!bound) {
    error = ErrorInfo{CalcError::TooManyVariables, -1};
    status = SampleStatus::Fatal;
    return false;
  }
  ErrorInfo localError;
  bool ok = false;
  const Node& node = ast.nodes[nodeIndex];
  if (node.kind == NodeKind::Relation) {
    if (node.op != static_cast<uint8_t>(RelationOp::Equal)) {
      status = SampleStatus::Fatal;
      error = ErrorInfo{CalcError::RelationNotAllowed, node.position};
      unbindVar(context, binding);
      return false;
    }
    double lhs = 0.0;
    double rhs = 0.0;
    if (evaluateNode(ast, node.a, context, lhs, localError) && evaluateNode(ast, node.b, context, rhs, localError)) {
      out = lhs - rhs;
      ok = true;
    }
  } else {
    ok = evaluateNode(ast, nodeIndex, context, out, localError);
  }
  unbindVar(context, binding);
  if (!ok) {
    error = localError;
    status = (localError.code == CalcError::Domain || localError.code == CalcError::DivisionByZero ||
              localError.code == CalcError::Overflow)
                 ? SampleStatus::Undefined
                 : SampleStatus::Fatal;
    return false;
  }
  if (!std::isfinite(out)) {
    status = SampleStatus::Undefined;
    error = ErrorInfo{CalcError::Domain, node.position};
    return false;
  }
  status = SampleStatus::Ok;
  return true;
}

bool evaluateAt(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, const VarKey& key, const double x,
                double& out, ErrorInfo& error, SampleStatus& status) {
  return evaluateAtValue(ast, nodeIndex, context, key, x, out, error, status);
}

void addRealRoot(EngineResult& result, const double candidate) {
  if (!std::isfinite(candidate)) return;
  if (result.rootCount >= kMaxSolveRoots) return;
  for (int i = 0; i < result.rootCount; ++i) {
    if (std::fabs(result.roots[i] - candidate) <= kRootTolerance * (1.0 + std::fabs(candidate))) return;
  }
  result.roots[result.rootCount++] = candidate;
}

void addComplexRoot(EngineResult& result, const ComplexNumber& candidate) {
  if (!std::isfinite(candidate.real) || !std::isfinite(candidate.imag)) return;
  if (std::fabs(candidate.imag) <= 1e-7 * (1.0 + std::fabs(candidate.real))) {
    addRealRoot(result, candidate.real);
    return;
  }
  if (result.complexRootCount >= kMaxSolveRoots) return;
  for (int i = 0; i < result.complexRootCount; ++i) {
    if (std::fabs(result.complexRoots[i].real - candidate.real) <= kRootTolerance &&
        std::fabs(result.complexRoots[i].imag - candidate.imag) <= kRootTolerance) {
      return;
    }
  }
  result.complexRoots[result.complexRootCount++] = candidate;
}

void sortRoots(EngineResult& result) {
  for (int i = 1; i < result.rootCount; ++i) {
    const double value = result.roots[i];
    int j = i - 1;
    while (j >= 0 && result.roots[j] > value) {
      result.roots[j + 1] = result.roots[j];
      --j;
    }
    result.roots[j + 1] = value;
  }
}

bool nodeContainsVariable(const Ast& ast, const uint8_t nodeIndex, const VarKey& key, int depth = 0) {
  if (nodeIndex >= ast.count || depth > kMaxParseDepth) return false;
  const Node& node = ast.nodes[nodeIndex];
  switch (node.kind) {
    case NodeKind::Number:
    case NodeKind::Constant:
    case NodeKind::List:
    case NodeKind::Matrix:
      return false;
    case NodeKind::Variable: {
      VarKey nodeKey;
      return varKeyFromNode(ast, nodeIndex, nodeKey) && varKeyEquals(nodeKey, key);
    }
    case NodeKind::Unary:
    case NodeKind::Convert:
      return nodeContainsVariable(ast, node.a, key, depth + 1) ||
             (node.kind == NodeKind::Convert && nodeContainsVariable(ast, node.b, key, depth + 1));
    case NodeKind::Binary:
    case NodeKind::Relation:
      return nodeContainsVariable(ast, node.a, key, depth + 1) || nodeContainsVariable(ast, node.b, key, depth + 1);
    case NodeKind::Call:
    case NodeKind::UserCall:
      for (uint8_t arg = node.a; arg != kNoNode; arg = ast.nodes[arg].next) {
        if (nodeContainsVariable(ast, arg, key, depth + 1)) return true;
      }
      return false;
  }
  return false;
}

struct Poly {
  int degree = 0;
  double coeff[kMaxPolynomialDegree + 1] = {};
};

struct PolyScratch {
  CalcArray<Poly> storage;
  int used = 0;
};

struct PolyFrame {
  PolyScratch& scratch;
  int mark;
  Poly* value = nullptr;
  explicit PolyFrame(PolyScratch& target) : scratch(target), mark(target.used) {
    if (target.used < static_cast<int>(target.storage.size())) value = &target.storage.data()[target.used++];
  }
  ~PolyFrame() { scratch.used = mark; }
  PolyFrame(const PolyFrame&) = delete;
  PolyFrame& operator=(const PolyFrame&) = delete;
};

Poly polyConstant(const double value) {
  Poly p;
  p.degree = 0;
  p.coeff[0] = value;
  return p;
}

void trimPoly(Poly& p) {
  while (p.degree > 0 && std::fabs(p.coeff[p.degree]) <= 1e-13) --p.degree;
  if (p.degree == 0 && std::fabs(p.coeff[0]) <= 1e-13) p.coeff[0] = 0.0;
}

bool polyAdd(const Poly& a, const Poly& b, Poly& out, const double sign = 1.0) {
  Poly result;
  result.degree = a.degree > b.degree ? a.degree : b.degree;
  if (result.degree > kMaxPolynomialDegree) return false;
  for (int i = 0; i <= result.degree; ++i) {
    const double av = i <= a.degree ? a.coeff[i] : 0.0;
    const double bv = i <= b.degree ? b.coeff[i] : 0.0;
    result.coeff[i] = av + sign * bv;
  }
  trimPoly(result);
  out = result;
  return true;
}

bool polyMul(const Poly& a, const Poly& b, Poly& out) {
  Poly result;
  result.degree = a.degree + b.degree;
  if (result.degree > kMaxPolynomialDegree) return false;
  for (int i = 0; i <= a.degree; ++i) {
    for (int j = 0; j <= b.degree; ++j) result.coeff[i + j] += a.coeff[i] * b.coeff[j];
  }
  trimPoly(result);
  out = result;
  return true;
}

__attribute__((noinline)) bool polyPow(const Poly& base, const int64_t exponent, Poly& out) {
  if (exponent < 0 || exponent > kMaxPolynomialDegree) return false;
  Poly result = polyConstant(1.0);
  Poly factor = base;
  int64_t power = exponent;
  while (power > 0) {
    if ((power & 1) != 0) {
      if (!polyMul(result, factor, result)) return false;
    }
    power >>= 1;
    if (power > 0 && !polyMul(factor, factor, factor)) return false;
  }
  out = result;
  return true;
}

// Poly helpers build into a local before assigning out, so out may alias the left operand.
bool extractPolynomialImpl(const Ast& ast, const uint8_t nodeIndex, const VarKey& key, EvalContext& context, Poly& out,
                           ErrorInfo& error, const int depth, PolyScratch& scratch) {
  if (nodeIndex >= ast.count || depth > kMaxParseDepth) {
    error = ErrorInfo{CalcError::TooComplex, 0};
    return false;
  }
  const Node& node = ast.nodes[nodeIndex];
  if (!nodeContainsVariable(ast, nodeIndex, key)) {
    double value = 0.0;
    if (!evaluateNode(ast, nodeIndex, context, value, error)) return false;
    if (!std::isfinite(value)) {
      error = ErrorInfo{CalcError::Domain, node.position};
      return false;
    }
    out = polyConstant(value);
    return true;
  }
  switch (node.kind) {
    case NodeKind::Variable: {
      VarKey nodeKey;
      if (varKeyFromNode(ast, nodeIndex, nodeKey) && varKeyEquals(nodeKey, key)) {
        out = Poly{};
        out.degree = 1;
        out.coeff[0] = 0.0;
        out.coeff[1] = 1.0;
        return true;
      }
      error = ErrorInfo{CalcError::Unsupported, node.position};
      return false;
    }
    case NodeKind::Unary: {
      if (node.op != static_cast<uint8_t>(UnaryOp::Negate)) {
        error = ErrorInfo{CalcError::Unsupported, node.position};
        return false;
      }
      if (!extractPolynomialImpl(ast, node.a, key, context, out, error, depth + 1, scratch)) return false;
      for (int i = 0; i <= out.degree; ++i) out.coeff[i] = -out.coeff[i];
      return true;
    }
    case NodeKind::Binary: {
      if (!extractPolynomialImpl(ast, node.a, key, context, out, error, depth + 1, scratch)) return false;
      PolyFrame frame(scratch);
      if (frame.value == nullptr) {
        error = ErrorInfo{CalcError::TooComplex, node.position};
        return false;
      }
      Poly& right = *frame.value;
      if (!extractPolynomialImpl(ast, node.b, key, context, right, error, depth + 1, scratch)) return false;
      switch (static_cast<BinaryOp>(node.op)) {
        case BinaryOp::Add:
          return polyAdd(out, right, out, 1.0);
        case BinaryOp::Subtract:
          return polyAdd(out, right, out, -1.0);
        case BinaryOp::Multiply:
          if (!polyMul(out, right, out)) {
            error = ErrorInfo{CalcError::TooComplex, node.position};
            return false;
          }
          return true;
        case BinaryOp::Divide: {
          trimPoly(right);
          if (right.degree != 0 || right.coeff[0] == 0.0) {
            error = ErrorInfo{CalcError::Unsupported, node.position};
            return false;
          }
          for (int i = 0; i <= out.degree; ++i) out.coeff[i] /= right.coeff[0];
          return true;
        }
        case BinaryOp::Power: {
          trimPoly(right);
          if (right.degree != 0) {
            error = ErrorInfo{CalcError::Unsupported, node.position};
            return false;
          }
          const double exponent = right.coeff[0];
          if (std::floor(exponent) != exponent || exponent < 0.0 || exponent > kMaxPolynomialDegree) {
            error = ErrorInfo{CalcError::Unsupported, node.position};
            return false;
          }
          if (!polyPow(out, static_cast<int64_t>(exponent), out)) {
            error = ErrorInfo{CalcError::TooComplex, node.position};
            return false;
          }
          return true;
        }
        default:
          error = ErrorInfo{CalcError::Unsupported, node.position};
          return false;
      }
    }
    case NodeKind::Relation:
      if (node.op != static_cast<uint8_t>(RelationOp::Equal)) {
        error = ErrorInfo{CalcError::RelationNotAllowed, node.position};
        return false;
      }
      {
        if (!extractPolynomialImpl(ast, node.a, key, context, out, error, depth + 1, scratch)) return false;
        PolyFrame frame(scratch);
        if (frame.value == nullptr) {
          error = ErrorInfo{CalcError::TooComplex, node.position};
          return false;
        }
        if (!extractPolynomialImpl(ast, node.b, key, context, *frame.value, error, depth + 1, scratch)) return false;
        return polyAdd(out, *frame.value, out, -1.0);
      }
    default:
      error = ErrorInfo{CalcError::Unsupported, node.position};
      return false;
  }
}

bool extractPolynomial(const Ast& ast, const uint8_t nodeIndex, const VarKey& key, EvalContext& context, Poly& out,
                       ErrorInfo& error, const int depth = 0) {
  PolyScratch scratch;
  if (!scratch.storage.allocate(kMaxParseDepth + 2)) {
    error = ErrorInfo{CalcError::TooComplex, 0};
    return false;
  }
  return extractPolynomialImpl(ast, nodeIndex, key, context, out, error, depth, scratch);
}

double polyEvaluate(const Poly& poly, const double x) {
  double value = 0.0;
  for (int i = poly.degree; i >= 0; --i) value = value * x + poly.coeff[i];
  return value;
}

bool integerValueClose(const double value, int64_t& out) {
  if (!std::isfinite(value)) return false;
  if (std::fabs(value) > 1e12) return false;
  const double rounded = std::round(value);
  if (std::fabs(value - rounded) > 1e-8 * (1.0 + std::fabs(rounded))) return false;
  out = static_cast<int64_t>(rounded);
  return true;
}

void factorDivisors(const int64_t n, int64_t* out, int& count, const int capacity) {
  count = 0;
  if (n == 0) return;
  const int64_t absN = n < 0 ? -n : n;
  for (int64_t d = 1; d * d <= absN && count < capacity - 1; ++d) {
    if ((absN % d) != 0) continue;
    out[count++] = d;
    if (d != absN / d && count < capacity) out[count++] = absN / d;
  }
}

bool addPolynomialRoots(const Poly& polynomial, EngineResult& result);

bool deflatePolynomial(const Poly& poly, const double root, Poly& out) {
  if (poly.degree <= 0) return false;
  out = Poly{};
  out.degree = poly.degree - 1;
  double carry = poly.coeff[poly.degree];
  out.coeff[poly.degree - 1] = carry;
  for (int i = poly.degree - 1; i >= 1; --i) {
    carry = poly.coeff[i] + root * carry;
    out.coeff[i - 1] = carry;
  }
  return true;
}

void durandKerner(const Poly& poly, EngineResult& result) {
  const int degree = poly.degree;
  if (degree <= 0) return;
  const double lead = poly.coeff[degree];
  if (std::fabs(lead) < 1e-15) return;
  double monic[kMaxPolynomialDegree + 1] = {};
  for (int i = 0; i <= degree; ++i) monic[i] = poly.coeff[i] / lead;
  double radius = 1.0;
  for (int i = 0; i < degree; ++i) {
    const double magnitude = std::pow(std::fabs(monic[i]), 1.0 / static_cast<double>(degree - i));
    if (magnitude > radius) radius = magnitude;
  }
  ComplexNumber roots[kMaxPolynomialDegree] = {};
  for (int i = 0; i < degree; ++i) {
    const double angle = 2.0 * 3.14159265358979323846 * static_cast<double>(i) / static_cast<double>(degree) + 0.4;
    roots[i] = ComplexNumber{radius * std::cos(angle), radius * std::sin(angle)};
  }
  for (int iteration = 0; iteration < 400; ++iteration) {
    double maxDelta = 0.0;
    for (int i = 0; i < degree; ++i) {
      ComplexNumber value{monic[degree], 0.0};
      for (int k = degree - 1; k >= 0; --k) {
        value = complexAdd(complexMul(value, roots[i]), ComplexNumber{monic[k], 0.0});
      }
      ComplexNumber denominator{1.0, 0.0};
      for (int j = 0; j < degree; ++j) {
        if (j == i) continue;
        denominator = complexMul(denominator, complexSub(roots[i], roots[j]));
      }
      bool byZero = false;
      const ComplexNumber quotient = complexDiv(value, denominator, byZero);
      if (byZero) continue;
      roots[i] = complexSub(roots[i], quotient);
      const double delta = complexAbs(quotient);
      if (delta > maxDelta) maxDelta = delta;
    }
    if (maxDelta < 1e-11) break;
  }
  for (int i = 0; i < degree; ++i) addComplexRoot(result, roots[i]);
}

bool addPolynomialRoots(const Poly& input, EngineResult& result) {
  Poly poly = input;
  trimPoly(poly);
  if (poly.degree <= 0) return true;
  if (poly.degree == 1) {
    addRealRoot(result, -poly.coeff[0] / poly.coeff[1]);
    return true;
  }
  if (poly.degree == 2) {
    const double a = poly.coeff[2];
    const double b = poly.coeff[1];
    const double c = poly.coeff[0];
    const double discriminant = b * b - 4.0 * a * c;
    if (discriminant >= 0.0) {
      const double root = std::sqrt(discriminant);
      const double q = -0.5 * (b + (b >= 0.0 ? root : -root));
      if (q != 0.0) {
        addRealRoot(result, q / a);
        addRealRoot(result, c / q);
      } else {
        addRealRoot(result, 0.0);
      }
    } else {
      const double real = -b / (2.0 * a);
      const double imag = std::sqrt(-discriminant) / (2.0 * a);
      addComplexRoot(result, ComplexNumber{real, imag});
      addComplexRoot(result, ComplexNumber{real, -imag});
    }
    return true;
  }
  // Rational root search for the integer-scaled polynomial.
  Poly work = poly;
  CalcArray<int64_t> pDivisors;
  CalcArray<int64_t> qDivisors;
  if (!pDivisors.allocate(128) || !qDivisors.allocate(128)) {
    result.error = ErrorInfo{CalcError::TooComplex, -1};
    return false;
  }
  {
    int64_t* pDiv = pDivisors.data();
    int64_t* qDiv = qDivisors.data();
    for (int pass = 0; pass < kMaxPolynomialDegree && work.degree > 2; ++pass) {
      double scale = 1.0;
      bool allInteger = false;
      int64_t ints[kMaxPolynomialDegree + 1] = {};
      for (int attempt = 1; attempt <= 5; ++attempt) {
        bool ok = true;
        for (int i = 0; i <= work.degree; ++i) {
          if (!integerValueClose(work.coeff[i] * scale, ints[i])) {
            ok = false;
            break;
          }
        }
        if (ok) {
          allInteger = true;
          break;
        }
        scale *= 10.0;
      }
      if (!allInteger) break;
      int pCount = 0;
      int qCount = 0;
      factorDivisors(ints[0], pDiv, pCount, 128);
      factorDivisors(ints[work.degree], qDiv, qCount, 128);
      bool found = false;
      double foundRoot = 0.0;
      for (int pi = 0; pi < pCount && !found; ++pi) {
        for (int qi = 0; qi < qCount && !found; ++qi) {
          for (int signIndex = 0; signIndex < 2 && !found; ++signIndex) {
            if (qDiv[qi] == 0) continue;
            const double candidate =
                static_cast<double>(signIndex == 0 ? pDiv[pi] : -pDiv[pi]) / static_cast<double>(qDiv[qi]);
            if (std::fabs(polyEvaluate(work, candidate)) <= 1e-8 * (1.0 + std::fabs(candidate))) {
              found = true;
              foundRoot = candidate;
            }
          }
        }
      }
      if (!found) break;
      addRealRoot(result, foundRoot);
      Poly reduced;
      if (!deflatePolynomial(work, foundRoot, reduced)) break;
      work = reduced;
      trimPoly(work);
    }
  }
  if (work.degree <= 0) return true;
  if (work.degree <= 2) return addPolynomialRoots(work, result);
  durandKerner(work, result);
  return true;
}

bool bisect(const Ast& ast, const uint8_t exprNode, EvalContext& context, const VarKey& key, double a, double b,
            double fa, double fb, double& root, ErrorInfo& error) {
  if (fa == 0.0) {
    root = a;
    return true;
  }
  if (fb == 0.0) {
    root = b;
    return true;
  }
  for (int i = 0; i < 60; ++i) {
    const double mid = (a + b) * 0.5;
    double fm = 0.0;
    SampleStatus status = SampleStatus::Ok;
    if (!evaluateAt(ast, exprNode, context, key, mid, fm, error, status)) return false;
    if (std::fabs(fm) <= kZeroTolerance) {
      root = mid;
      return true;
    }
    if ((b - a) <= 1e-12 * (1.0 + std::fabs(a) + std::fabs(b))) {
      root = mid;
      return true;
    }
    if ((fa < 0.0 && fm > 0.0) || (fa > 0.0 && fm < 0.0)) {
      b = mid;
      fb = fm;
    } else {
      a = mid;
      fa = fm;
    }
  }
  root = (a + b) * 0.5;
  return true;
}

double goldenMinimizeAbs(const Ast& ast, const uint8_t exprNode, EvalContext& context, const VarKey& key, double a,
                         double b, double& bestValue, ErrorInfo& error, bool& ok) {
  const double phi = 0.6180339887498949;
  double c = b - phi * (b - a);
  double d = a + phi * (b - a);
  double fc = 0.0;
  double fd = 0.0;
  SampleStatus status = SampleStatus::Ok;
  ok = evaluateAt(ast, exprNode, context, key, c, fc, error, status) &&
       evaluateAt(ast, exprNode, context, key, d, fd, error, status);
  if (!ok) return 0.5 * (a + b);
  fc = std::fabs(fc);
  fd = std::fabs(fd);
  for (int i = 0; i < 60; ++i) {
    if (std::fabs(b - a) <= 1e-12 * (1.0 + std::fabs(a) + std::fabs(b))) break;
    if (fc < fd) {
      b = d;
      d = c;
      fd = fc;
      c = b - phi * (b - a);
      double value = 0.0;
      ok = evaluateAt(ast, exprNode, context, key, c, value, error, status);
      if (!ok) return 0.5 * (a + b);
      fc = std::fabs(value);
    } else {
      a = c;
      c = d;
      fc = fd;
      d = a + phi * (b - a);
      double value = 0.0;
      ok = evaluateAt(ast, exprNode, context, key, d, value, error, status);
      if (!ok) return 0.5 * (a + b);
      fd = std::fabs(value);
    }
  }
  const double mid = 0.5 * (a + b);
  double value = 0.0;
  status = SampleStatus::Ok;
  ok = evaluateAt(ast, exprNode, context, key, mid, value, error, status);
  bestValue = ok ? std::fabs(value) : std::fabs(fc < fd ? fc : fd);
  return mid;
}

void collectVariables(const Ast& ast, const uint8_t nodeIndex, VarKey* keys, int& count, bool& overflow,
                      const int depth = 0) {
  if (nodeIndex >= ast.count || overflow || depth > kMaxParseDepth) return;
  const Node& node = ast.nodes[nodeIndex];
  switch (node.kind) {
    case NodeKind::Number:
    case NodeKind::Constant:
    case NodeKind::List:
    case NodeKind::Matrix:
      return;
    case NodeKind::Variable: {
      VarKey key;
      if (!varKeyFromNode(ast, nodeIndex, key)) return;
      for (int i = 0; i < count; ++i) {
        if (varKeyEquals(keys[i], key)) return;
      }
      if (count >= kMaxLinearUnknowns) {
        overflow = true;
        return;
      }
      keys[count++] = key;
      return;
    }
    case NodeKind::Unary:
      collectVariables(ast, node.a, keys, count, overflow, depth + 1);
      return;
    case NodeKind::Convert:
    case NodeKind::Binary:
    case NodeKind::Relation:
      collectVariables(ast, node.a, keys, count, overflow, depth + 1);
      collectVariables(ast, node.b, keys, count, overflow, depth + 1);
      return;
    case NodeKind::Call:
    case NodeKind::UserCall:
      for (uint8_t arg = node.a; arg != kNoNode; arg = ast.nodes[arg].next) {
        collectVariables(ast, arg, keys, count, overflow, depth + 1);
      }
      return;
  }
}

bool evaluateSystemEquation(const Ast& ast, const uint8_t nodeIndex, EvalContext& context, const VarKey* keys,
                            const double* values, const int keyCount, double& out, ErrorInfo& error) {
  error = ErrorInfo{};
  Binding bindings[kMaxLinearUnknowns] = {};
  int bound = 0;
  for (int i = 0; i < keyCount; ++i) {
    bool ok = false;
    bindVar(context, keys[i], Value::real(values[i]), bindings[bound], ok);
    if (!ok) {
      for (int j = bound - 1; j >= 0; --j) unbindVar(context, bindings[j]);
      error = ErrorInfo{CalcError::TooManyVariables, -1};
      return false;
    }
    ++bound;
  }
  ErrorInfo localError;
  bool ok = false;
  const Node& node = ast.nodes[nodeIndex];
  if (node.kind != NodeKind::Relation || node.op != static_cast<uint8_t>(RelationOp::Equal)) {
    localError = ErrorInfo{CalcError::InvalidSystem, node.position};
  } else {
    double lhs = 0.0;
    double rhs = 0.0;
    if (evaluateNode(ast, node.a, context, lhs, localError) && evaluateNode(ast, node.b, context, rhs, localError)) {
      out = lhs - rhs;
      ok = true;
    }
  }
  for (int i = bound - 1; i >= 0; --i) unbindVar(context, bindings[i]);
  if (!ok) {
    error = localError;
    return false;
  }
  return true;
}

bool gaussianSolve(double matrix[kMaxLinearUnknowns][kMaxLinearUnknowns + 1], const int n, double* solution) {
  double maxCoefficient = 0.0;
  for (int row = 0; row < n; ++row) {
    for (int col = 0; col < n; ++col) {
      maxCoefficient = std::fmax(maxCoefficient, std::fabs(matrix[row][col]));
    }
  }
  if (maxCoefficient == 0.0) return false;
  for (int col = 0; col < n; ++col) {
    int pivot = col;
    double best = std::fabs(matrix[col][col]);
    for (int row = col + 1; row < n; ++row) {
      const double magnitude = std::fabs(matrix[row][col]);
      if (magnitude > best) {
        best = magnitude;
        pivot = row;
      }
    }
    if (best <= 1e-12 * maxCoefficient) return false;
    if (pivot != col) {
      for (int k = col; k <= n; ++k) {
        const double temp = matrix[col][k];
        matrix[col][k] = matrix[pivot][k];
        matrix[pivot][k] = temp;
      }
    }
    for (int row = col + 1; row < n; ++row) {
      const double factor = matrix[row][col] / matrix[col][col];
      if (factor == 0.0) continue;
      for (int k = col; k <= n; ++k) matrix[row][k] -= factor * matrix[col][k];
      matrix[row][col] = 0.0;
    }
  }
  for (int row = n - 1; row >= 0; --row) {
    double sum = matrix[row][n];
    for (int col = row + 1; col < n; ++col) sum -= matrix[row][col] * solution[col];
    const double pivot = matrix[row][row];
    if (std::fabs(pivot) <= 1e-14 || !std::isfinite(pivot)) return false;
    solution[row] = sum / pivot;
    if (!std::isfinite(solution[row])) return false;
  }
  return true;
}

__attribute__((noinline)) bool solveNonlinearSystem(const Ast& ast, const uint8_t* args, const int equationCount,
                                                    EvalContext& context, const VarKey* keys, const int keyCount,
                                                    EngineResult& result) {
  // Nonlinear systems: Newton with deterministic multi-start seeds.
  const double seeds[6][kMaxLinearUnknowns] = {
      {0, 0, 0, 0, 0, 0, 0, 0},        {1, 1, 1, 1, 1, 1, 1, 1},          {-1, 1, -1, 1, -1, 1, -1, 1},
      {2, -1, 0.5, 2, -1, 0.5, 2, -1}, {-2, 2, -0.5, -2, 2, -0.5, -2, 2}, {0.5, -0.5, 2, -2, 1, -1, 0, 0},
  };
  for (int seed = 0; seed < 6; ++seed) {
    double x[kMaxLinearUnknowns] = {};
    for (int i = 0; i < keyCount; ++i) x[i] = seeds[seed][i];
    bool converged = false;
    for (int iteration = 0; iteration < 40; ++iteration) {
      double f[kMaxLinearUnknowns] = {};
      double maxF = 0.0;
      ErrorInfo error;
      bool ok = true;
      for (int row = 0; row < keyCount && ok; ++row) {
        if (!evaluateSystemEquation(ast, args[row], context, keys, x, keyCount, f[row], error)) {
          result.error = error;
          ok = false;
          break;
        }
        maxF = std::fmax(maxF, std::fabs(f[row]));
      }
      if (!ok) break;
      if (maxF < 1e-9) {
        converged = true;
        break;
      }
      double jacobian[kMaxLinearUnknowns][kMaxLinearUnknowns + 1] = {};
      for (int col = 0; col < keyCount; ++col) {
        const double h = 1e-6 * (1.0 + std::fabs(x[col]));
        const double saved = x[col];
        x[col] = saved + h;
        for (int row = 0; row < keyCount; ++row) {
          double shifted = 0.0;
          if (!evaluateSystemEquation(ast, args[row], context, keys, x, keyCount, shifted, error)) {
            ok = false;
            break;
          }
          jacobian[row][col] = (shifted - f[row]) / h;
        }
        x[col] = saved;
        if (!ok) break;
      }
      if (!ok) break;
      for (int row = 0; row < keyCount; ++row) jacobian[row][keyCount] = -f[row];
      double delta[kMaxLinearUnknowns] = {};
      if (!gaussianSolve(jacobian, keyCount, delta)) break;
      double maxStep = 0.0;
      for (int i = 0; i < keyCount; ++i) {
        x[i] += delta[i];
        maxStep = std::fmax(maxStep, std::fabs(delta[i]));
      }
      if (maxStep < 1e-12) {
        converged = true;
        break;
      }
    }
    if (converged) {
      result.rootCount = keyCount;
      result.rootVariableCount = keyCount;
      for (int i = 0; i < keyCount; ++i) {
        result.rootVariables[i] = keys[i].symbol;
        std::memcpy(result.rootVariableNames[i], keys[i].name, sizeof(result.rootVariableNames[i]));
        result.rootVariableNames[i][kMaxNameLength] = '\0';
        result.roots[i] = x[i];
      }
      result.ok = true;
      return true;
    }
  }
  result.error = ErrorInfo{CalcError::NotConverged, ast.nodes[args[0]].position};
  return false;
}

__attribute__((noinline)) bool solveLinearSystem(const Ast& ast, const uint8_t* args, const int equationCount,
                                                 EvalContext& context, EngineResult& result) {
  if (equationCount < 2 || equationCount > kMaxLinearUnknowns) {
    result.error = ErrorInfo{CalcError::InvalidSystem, ast.nodes[args[0]].position};
    return false;
  }
  VarKey keys[kMaxLinearUnknowns] = {};
  int keyCount = 0;
  bool overflow = false;
  for (int i = 0; i < equationCount; ++i) {
    const Node& node = ast.nodes[args[i]];
    if (node.kind != NodeKind::Relation || node.op != static_cast<uint8_t>(RelationOp::Equal)) {
      result.error = ErrorInfo{CalcError::InvalidSystem, node.position};
      return false;
    }
    collectVariables(ast, node.a, keys, keyCount, overflow);
    collectVariables(ast, node.b, keys, keyCount, overflow);
  }
  if (overflow || keyCount != equationCount) {
    result.error = ErrorInfo{CalcError::InvalidSystem, ast.nodes[args[0]].position};
    return false;
  }
  for (int i = 1; i < keyCount; ++i) {
    const VarKey value = keys[i];
    int j = i - 1;
    while (j >= 0 && varKeyLess(value, keys[j])) {
      keys[j + 1] = keys[j];
      --j;
    }
    keys[j + 1] = value;
  }

  double values[kMaxLinearUnknowns] = {};
  bool linear = true;
  for (int row = 0; row < equationCount && linear; ++row) {
    for (int j = 0; j < keyCount; ++j) values[j] = 0.0;
    double constant = 0.0;
    ErrorInfo error;
    if (!evaluateSystemEquation(ast, args[row], context, keys, values, keyCount, constant, error)) {
      result.error = error;
      return false;
    }
    for (int col = 0; col < keyCount; ++col) {
      for (int j = 0; j < keyCount; ++j) values[j] = 0.0;
      values[col] = 1.0;
      double atUnit = 0.0;
      if (!evaluateSystemEquation(ast, args[row], context, keys, values, keyCount, atUnit, error)) {
        result.error = error;
        return false;
      }
      result.linearWork[row][col] = atUnit - constant;
    }
    result.linearWork[row][keyCount] = -constant;
    for (int pass = 0; pass < 2; ++pass) {
      for (int j = 0; j < keyCount; ++j) {
        values[j] = pass == 0 ? 1.0 + 0.25 * j : ((j % 2 == 0 ? 1.0 : -1.0) * (1.25 + 0.1 * j));
      }
      double actual = 0.0;
      if (!evaluateSystemEquation(ast, args[row], context, keys, values, keyCount, actual, error)) {
        result.error = error;
        return false;
      }
      double predicted = constant;
      double scale = 1.0 + std::fabs(constant);
      for (int j = 0; j < keyCount; ++j) {
        const double term = result.linearWork[row][j] * values[j];
        predicted += term;
        scale += std::fabs(term);
      }
      if (!std::isfinite(actual) || !std::isfinite(predicted) || std::fabs(actual - predicted) > 1e-6 * scale) {
        linear = false;
        break;
      }
    }
  }

  if (linear) {
    double solution[kMaxLinearUnknowns] = {};
    if (!gaussianSolve(result.linearWork, keyCount, solution)) {
      result.error = ErrorInfo{CalcError::SingularSystem, ast.nodes[args[0]].position};
      return false;
    }
    result.rootCount = keyCount;
    result.rootVariableCount = keyCount;
    for (int i = 0; i < keyCount; ++i) {
      result.rootVariables[i] = keys[i].symbol;
      std::memcpy(result.rootVariableNames[i], keys[i].name, sizeof(result.rootVariableNames[i]));
      result.rootVariableNames[i][kMaxNameLength] = '\0';
      result.roots[i] = solution[i];
    }
    result.solveLo = 0.0;
    result.solveHi = 0.0;
    result.ok = true;
    return true;
  }

  return solveNonlinearSystem(ast, args, equationCount, context, keys, keyCount, result);
}

__attribute__((noinline)) bool solveInequality(const Ast& ast, const uint8_t relationNode, const VarKey& key,
                                               EvalContext& context, EngineResult& result) {
  const Node& relation = ast.nodes[relationNode];
  if (relation.kind != NodeKind::Relation || relation.op == static_cast<uint8_t>(RelationOp::Equal) ||
      relation.op == static_cast<uint8_t>(RelationOp::NotEqual)) {
    result.error = ErrorInfo{CalcError::Unsupported, relation.position};
    return false;
  }
  Poly left;
  Poly right;
  ErrorInfo error;
  if (!extractPolynomial(ast, relation.a, key, context, left, error) ||
      !extractPolynomial(ast, relation.b, key, context, right, error)) {
    result.error = error;
    return false;
  }
  Poly difference;
  polyAdd(left, right, difference, -1.0);
  trimPoly(difference);
  if (!addPolynomialRoots(difference, result)) return false;
  sortRoots(result);
  if (result.rootCount == 0 && result.complexRootCount == 0) {
    const double value = polyEvaluate(difference, 0.0);
    bool satisfied = false;
    switch (static_cast<RelationOp>(relation.op)) {
      case RelationOp::Less:
        satisfied = value < 0.0;
        break;
      case RelationOp::LessEqual:
        satisfied = value <= 0.0;
        break;
      case RelationOp::Greater:
        satisfied = value > 0.0;
        break;
      case RelationOp::GreaterEqual:
        satisfied = value >= 0.0;
        break;
      default:
        break;
    }
    if (satisfied) {
      result.intervals[0] = SolveInterval{-kInfinity, kInfinity, false, false};
      result.intervalCount = 1;
    }
    result.ok = true;
    result.rootCount = 0;
    return true;
  }
  double boundaries[kMaxSolveRoots + 2] = {};
  int boundaryCount = 0;
  boundaries[boundaryCount++] = -kInfinity;
  for (int i = 0; i < result.rootCount; ++i) boundaries[boundaryCount++] = result.roots[i];
  boundaries[boundaryCount++] = kInfinity;
  auto satisfiedValue = [&](const double value) {
    switch (static_cast<RelationOp>(relation.op)) {
      case RelationOp::Less:
        return value < 0.0;
      case RelationOp::LessEqual:
        return value <= 0.0;
      case RelationOp::Greater:
        return value > 0.0;
      case RelationOp::GreaterEqual:
        return value >= 0.0;
      default:
        return false;
    }
  };
  for (int i = 0; i + 1 < boundaryCount && result.intervalCount < kMaxSolveRoots + 1; ++i) {
    const double a = boundaries[i];
    const double b = boundaries[i + 1];
    double sample = 0.0;
    if (std::isinf(a) && std::isinf(b)) {
      sample = 0.0;
    } else if (std::isinf(a)) {
      sample = b - 1.0;
    } else if (std::isinf(b)) {
      sample = a + 1.0;
    } else {
      sample = 0.5 * (a + b);
    }
    if (!satisfiedValue(polyEvaluate(difference, sample))) continue;
    SolveInterval interval;
    interval.lo = a;
    interval.hi = b;
    interval.loClosed = !std::isinf(a) && static_cast<RelationOp>(relation.op) != RelationOp::Less &&
                        static_cast<RelationOp>(relation.op) != RelationOp::Greater;
    interval.hiClosed = !std::isinf(b) && static_cast<RelationOp>(relation.op) != RelationOp::Less &&
                        static_cast<RelationOp>(relation.op) != RelationOp::Greater;
    result.intervals[result.intervalCount++] = interval;
  }
  result.complexRootCount = 0;
  result.ok = true;
  return true;
}

}  // namespace

bool solveStatement(const Ast& ast, const uint8_t solveCallNode, EvalContext& context, EngineResult& result) {
  if (solveCallNode >= ast.count) {
    result.error = ErrorInfo{CalcError::Syntax, -1};
    return false;
  }
  uint8_t args[kMaxCallArgs] = {};
  int argc = 0;
  for (uint8_t arg = ast.nodes[solveCallNode].a; arg != kNoNode; arg = ast.nodes[arg].next) {
    if (argc >= kMaxCallArgs) {
      result.error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[solveCallNode].position};
      return false;
    }
    args[argc++] = arg;
  }
  if (argc < 1) {
    result.error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[solveCallNode].position};
    return false;
  }
  // Matrix equation solve(A*X = B, X).
  if (argc == 2 && ast.nodes[args[0]].kind == NodeKind::Relation &&
      ast.nodes[args[0]].op == static_cast<uint8_t>(RelationOp::Equal) &&
      ast.nodes[args[1]].kind == NodeKind::Variable) {
    VarKey target;
    if (varKeyFromNode(ast, args[1], target)) {
      const uint8_t relationNode = args[0];
      const Node& relation = ast.nodes[relationNode];
      const Node& lhs = ast.nodes[relation.a];
      if (lhs.kind == NodeKind::Binary && lhs.op == static_cast<uint8_t>(BinaryOp::Multiply)) {
        bool lhsTarget = false;
        bool rhsTarget = false;
        const Node& leftOperand = ast.nodes[lhs.a];
        const Node& rightOperand = ast.nodes[lhs.b];
        if (leftOperand.kind == NodeKind::Variable) {
          VarKey key;
          lhsTarget = varKeyFromNode(ast, lhs.a, key) && varKeyEquals(key, target);
        }
        if (rightOperand.kind == NodeKind::Variable) {
          VarKey key;
          rhsTarget = varKeyFromNode(ast, lhs.b, key) && varKeyEquals(key, target);
        }
        if (lhsTarget != rhsTarget) {
          Value coefficient;
          Value rhsValue;
          ErrorInfo evalError;
          const uint8_t otherNode = lhsTarget ? lhs.b : lhs.a;
          if (evaluateValueNode(ast, otherNode, context, coefficient, evalError) &&
              evaluateValueNode(ast, relation.b, context, rhsValue, evalError) &&
              coefficient.kind == ValueKind::Matrix &&
              (rhsValue.kind == ValueKind::Matrix || rhsValue.kind == ValueKind::List)) {
            Value solution;
            CalcError code = CalcError::None;
            if (matrixSolveLinear(coefficient, rhsValue, context.workspace, solution, code)) {
              result.resultValue = solution;
              result.rootVariableCount = 1;
              result.rootVariables[0] = target.symbol;
              std::memcpy(result.rootVariableNames[0], target.name, sizeof(result.rootVariableNames[0]));
              result.ok = true;
              return true;
            }
            result.error = ErrorInfo{code, ast.nodes[relationNode].position};
            return false;
          }
        }
      }
    }
  }

  // Inequality: solve(relation, variable)
  if (ast.nodes[args[0]].kind == NodeKind::Relation &&
      ast.nodes[args[0]].op != static_cast<uint8_t>(RelationOp::Equal)) {
    if (argc != 2) {
      result.error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[solveCallNode].position};
      return false;
    }
    VarKey key;
    if (!varKeyFromNode(ast, args[1], key)) {
      result.error = ErrorInfo{CalcError::InvalidVariable, ast.nodes[args[1]].position};
      return false;
    }
    result.rootVariableCount = 1;
    result.rootVariables[0] = key.symbol;
    std::memcpy(result.rootVariableNames[0], key.name, sizeof(result.rootVariableNames[0]));
    return solveInequality(ast, args[0], key, context, result);
  }
  if (argc >= 2) {
    bool allRelations = true;
    for (int i = 0; i < argc; ++i) {
      if (ast.nodes[args[i]].kind != NodeKind::Relation) {
        allRelations = false;
        break;
      }
    }
    if (allRelations) return solveLinearSystem(ast, args, argc, context, result);
  }
  if (argc < 1 || argc > 4) {
    result.error = ErrorInfo{CalcError::ArgumentCount, ast.nodes[solveCallNode].position};
    return false;
  }

  const uint8_t exprNode = args[0];
  VarKey key;
  if (argc >= 2) {
    if (!varKeyFromNode(ast, args[1], key)) {
      result.error = ErrorInfo{CalcError::InvalidVariable, ast.nodes[args[1]].position};
      return false;
    }
  } else {
    key.symbol = static_cast<uint32_t>('x');
    key.name[0] = 'x';
    key.nameLength = 1;
  }
  result.rootVariables[0] = key.symbol;
  std::memcpy(result.rootVariableNames[0], key.name, sizeof(result.rootVariableNames[0]));
  result.rootVariableCount = 1;

  if (argc == 3) {
    // Guess mode: Newton from the supplied guess, then a narrow bracket scan.
    double guess = 0.0;
    ErrorInfo guessError;
    if (!evaluateNode(ast, args[2], context, guess, guessError)) {
      result.error = guessError;
      return false;
    }
    if (!std::isfinite(guess)) {
      result.error = ErrorInfo{CalcError::Domain, ast.nodes[args[2]].position};
      return false;
    }
    double x = guess;
    for (int iteration = 0; iteration < 40; ++iteration) {
      double y = 0.0;
      double plus = 0.0;
      double minus = 0.0;
      ErrorInfo error;
      SampleStatus status = SampleStatus::Ok;
      const double h = 1e-6 * (1.0 + std::fabs(x));
      if (!evaluateAt(ast, exprNode, context, key, x, y, error, status)) break;
      if (std::fabs(y) <= 1e-8) {
        addRealRoot(result, x);
        break;
      }
      if (!evaluateAt(ast, exprNode, context, key, x + h, plus, error, status) ||
          !evaluateAt(ast, exprNode, context, key, x - h, minus, error, status)) {
        break;
      }
      const double derivative = (plus - minus) / (2.0 * h);
      if (!std::isfinite(derivative) || std::fabs(derivative) < 1e-14) break;
      const double next = x - y / derivative;
      if (!std::isfinite(next)) break;
      if (std::fabs(next - x) <= 1e-12 * (1.0 + std::fabs(x))) {
        addRealRoot(result, next);
        break;
      }
      x = next;
    }
    if (result.rootCount == 0 && result.complexRootCount == 0) {
      const double lo = guess - 2.0 * (1.0 + std::fabs(guess));
      const double hi = guess + 2.0 * (1.0 + std::fabs(guess));
      result.solveLo = lo;
      result.solveHi = hi;
    } else {
      sortRoots(result);
      result.ok = true;
      return true;
    }
    // Fall through to bracket scanning around the guess.
  }

  double lo = kDefaultLo;
  double hi = kDefaultHi;
  if (argc == 4) {
    ErrorInfo error;
    if (!evaluateNode(ast, args[2], context, lo, error) || !evaluateNode(ast, args[3], context, hi, error)) {
      result.error = error;
      return false;
    }
    if (!std::isfinite(lo) || !std::isfinite(hi) || lo >= hi) {
      result.error = ErrorInfo{CalcError::Domain, ast.nodes[args[2]].position};
      return false;
    }
  }

  // Polynomial path: exact coefficients give closed-form/complex roots.
  Poly polynomial;
  ErrorInfo polyError;
  if (extractPolynomial(ast, exprNode, key, context, polynomial, polyError) && polynomial.degree >= 1) {
    trimPoly(polynomial);
    if (!addPolynomialRoots(polynomial, result)) return false;
    sortRoots(result);
    result.ok = true;
    return true;
  }
  if (polyError.code == CalcError::TooComplex) {
    result.error = polyError;
    return false;
  }

  result.solveLo = lo;
  result.solveHi = hi;
  result.rootCount = 0;
  result.complexRootCount = 0;

  double prevX = 0.0;
  double prevY = 0.0;
  double prevPrevX = 0.0;
  double prevPrevY = 0.0;
  bool prevValid = false;
  bool prevPrevValid = false;
  bool anyDefined = false;
  ErrorInfo lastError;
  bool fatal = false;

  for (int i = 0; i <= kSampleCount; ++i) {
    const double x = lo + (hi - lo) * static_cast<double>(i) / static_cast<double>(kSampleCount);
    double y = 0.0;
    ErrorInfo error;
    SampleStatus status = SampleStatus::Ok;
    if (!evaluateAt(ast, exprNode, context, key, x, y, error, status)) {
      if (status == SampleStatus::Fatal) {
        fatal = true;
        lastError = error;
        break;
      }
      prevValid = false;
      prevPrevValid = false;
      lastError = error;
      continue;
    }
    anyDefined = true;
    if (std::fabs(y) <= kZeroTolerance) addRealRoot(result, x);
    if (prevValid && ((prevY < 0.0 && y > 0.0) || (prevY > 0.0 && y < 0.0))) {
      double root = 0.0;
      ErrorInfo bracketError;
      if (bisect(ast, exprNode, context, key, prevX, x, prevY, y, root, bracketError)) {
        addRealRoot(result, root);
      }
    }
    // Even-multiplicity/tangent root: local minimum of |f| without a sign change.
    if (prevPrevValid && prevValid && i >= 2 && ((prevPrevY < 0.0 && y < 0.0) || (prevPrevY > 0.0 && y > 0.0))) {
      if (std::fabs(prevY) <= std::fabs(prevPrevY) && std::fabs(prevY) <= std::fabs(y)) {
        double best = 0.0;
        ErrorInfo minError;
        bool minOk = false;
        const double candidate = goldenMinimizeAbs(ast, exprNode, context, key, prevPrevX, x, best, minError, minOk);
        if (minOk && best <= 1e-7) addRealRoot(result, candidate);
      }
    }
    prevPrevX = prevX;
    prevPrevY = prevY;
    prevPrevValid = prevValid;
    prevX = x;
    prevY = y;
    prevValid = true;
  }

  if (fatal) {
    result.error = lastError;
    return false;
  }
  if (!anyDefined) {
    result.error = lastError.code != CalcError::None ? lastError : ErrorInfo{CalcError::Domain, -1};
    return false;
  }
  sortRoots(result);
  result.ok = true;
  return true;
}

}  // namespace calc
