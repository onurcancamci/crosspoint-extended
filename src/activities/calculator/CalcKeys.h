#pragma once

#include <cstdint>

namespace calc {

enum class CalcPage : uint8_t { Num = 0, Ops, Trig, Sym, Func, Count };

enum class KeyAction : uint8_t {
  InsertText = 0,
  Delete,
  Clear,
  Evaluate,
  OpenGraph,
  OpenHistory,
  OpenVars,
  OpenFuncs,
  OpenHelp,
  Back,
  SetAngle,
  CycleAngle,
  SetNumberFormat,
  SetNumberBase,
  StepDigits,
  ToggleComplex,
  ToggleBitWidth,
};

struct KeyDef {
  const char* label;
  const char* insert;
  KeyAction action;
  uint8_t value;
};

struct KeyGroup {
  const char* label;
  const KeyDef* keys;
  uint8_t cols;
  uint8_t rows;
};

// Backwards-compatible name for a single keypad page/group.
using KeyPage = KeyGroup;

struct KeyTab {
  const KeyGroup* groups;
  uint8_t count;
};

constexpr const char* kPi = "\xCF\x80";
constexpr const char* kTau = "\xCF\x84";
constexpr const char* kInf = "\xE2\x88\x9E";
constexpr const char* kMul = "\xC3\x97";
constexpr const char* kDiv = "\xC3\xB7";
constexpr const char* kMinus = "\xE2\x88\x92";
constexpr const char* kLe = "\xE2\x89\xA4";
constexpr const char* kGe = "\xE2\x89\xA5";
constexpr const char* kNe = "\xE2\x89\xA0";

constexpr KeyDef kNumKeys[] = {
    {"7", "7", KeyAction::InsertText, 0},       {"8", "8", KeyAction::InsertText, 0},
    {"9", "9", KeyAction::InsertText, 0},       {"DEL", nullptr, KeyAction::Delete, 0},
    {"AC", nullptr, KeyAction::Clear, 0},       {"4", "4", KeyAction::InsertText, 0},
    {"5", "5", KeyAction::InsertText, 0},       {"6", "6", KeyAction::InsertText, 0},
    {kMul, "*", KeyAction::InsertText, 0},      {kDiv, "/", KeyAction::InsertText, 0},
    {"1", "1", KeyAction::InsertText, 0},       {"2", "2", KeyAction::InsertText, 0},
    {"3", "3", KeyAction::InsertText, 0},       {"+", "+", KeyAction::InsertText, 0},
    {kMinus, "-", KeyAction::InsertText, 0},    {"0", "0", KeyAction::InsertText, 0},
    {".", ".", KeyAction::InsertText, 0},       {"x", "x", KeyAction::InsertText, 0},
    {"^", "^", KeyAction::InsertText, 0},       {"=", "=", KeyAction::InsertText, 0},
    {"(", "(", KeyAction::InsertText, 0},       {")", ")", KeyAction::InsertText, 0},
    {",", ",", KeyAction::InsertText, 0},       {"ans", "ans", KeyAction::InsertText, 0},
    {"ENTER", nullptr, KeyAction::Evaluate, 0}, {kPi, kPi, KeyAction::InsertText, 0},
    {"e", "e", KeyAction::InsertText, 0},       {"sqrt", "sqrt(", KeyAction::InsertText, 0},
    {"^2", "^2", KeyAction::InsertText, 0},     {"!", "!", KeyAction::InsertText, 0},
    {"sin", "sin(", KeyAction::InsertText, 0},  {"cos", "cos(", KeyAction::InsertText, 0},
    {"tan", "tan(", KeyAction::InsertText, 0},  {"ln", "ln(", KeyAction::InsertText, 0},
    {"log", "log(", KeyAction::InsertText, 0},
};

constexpr KeyDef kOpsKeys[] = {
    {"sqrt", "sqrt(", KeyAction::InsertText, 0},
    {"cbrt", "cbrt(", KeyAction::InsertText, 0},
    {"root", "root(", KeyAction::InsertText, 0},
    {"log", "log(", KeyAction::InsertText, 0},
    {"log2", "log2(", KeyAction::InsertText, 0},
    {"ln", "ln(", KeyAction::InsertText, 0},
    {"logb", "logb(", KeyAction::InsertText, 0},
    {"exp", "exp(", KeyAction::InsertText, 0},
    {"abs", "abs(", KeyAction::InsertText, 0},
    {"sign", "sign(", KeyAction::InsertText, 0},
    {"floor", "floor(", KeyAction::InsertText, 0},
    {"ceil", "ceil(", KeyAction::InsertText, 0},
    {"round", "round(", KeyAction::InsertText, 0},
    {"mod", "mod(", KeyAction::InsertText, 0},
    {"gcd", "gcd(", KeyAction::InsertText, 0},
    {"lcm", "lcm(", KeyAction::InsertText, 0},
    {"nCr", "nCr(", KeyAction::InsertText, 0},
    {"nPr", "nPr(", KeyAction::InsertText, 0},
    {"!", "!", KeyAction::InsertText, 0},
    {"%", "%", KeyAction::InsertText, 0},
    {"10^", "10^", KeyAction::InsertText, 0},
    {"e^", "e^", KeyAction::InsertText, 0},
    {"^2", "^2", KeyAction::InsertText, 0},
    {"^3", "^3", KeyAction::InsertText, 0},
    {"1/x", "1/", KeyAction::InsertText, 0},
    {"hypot", "hypot(", KeyAction::InsertText, 0},
    {"dms", "dms(", KeyAction::InsertText, 0},
    {"toDeg", "toDeg(", KeyAction::InsertText, 0},
    {"toRad", "toRad(", KeyAction::InsertText, 0},
    {"rand", "rand(", KeyAction::InsertText, 0},
    {"randint", "randint(", KeyAction::InsertText, 0},
    {"ans", "ans", KeyAction::InsertText, 0},
    {"x", "x", KeyAction::InsertText, 0},
    {kPi, kPi, KeyAction::InsertText, 0},
    {"e", "e", KeyAction::InsertText, 0},
};

constexpr KeyDef kTrigCircKeys[] = {
    {"sin", "sin(", KeyAction::InsertText, 0},     {"cos", "cos(", KeyAction::InsertText, 0},
    {"tan", "tan(", KeyAction::InsertText, 0},     {"asin", "asin(", KeyAction::InsertText, 0},
    {"acos", "acos(", KeyAction::InsertText, 0},   {"atan", "atan(", KeyAction::InsertText, 0},
    {"atan2", "atan2(", KeyAction::InsertText, 0}, {"sec", "sec(", KeyAction::InsertText, 0},
    {"csc", "csc(", KeyAction::InsertText, 0},     {"cot", "cot(", KeyAction::InsertText, 0},
    {"1/sin", "1/sin(", KeyAction::InsertText, 0}, {"1/cos", "1/cos(", KeyAction::InsertText, 0},
    {"1/tan", "1/tan(", KeyAction::InsertText, 0}, {"hypot", "hypot(", KeyAction::InsertText, 0},
    {"ans", "ans", KeyAction::InsertText, 0},
};

constexpr KeyDef kTrigHyperKeys[] = {
    {"sinh", "sinh(", KeyAction::InsertText, 0},   {"cosh", "cosh(", KeyAction::InsertText, 0},
    {"tanh", "tanh(", KeyAction::InsertText, 0},   {"asinh", "asinh(", KeyAction::InsertText, 0},
    {"acosh", "acosh(", KeyAction::InsertText, 0}, {"atanh", "atanh(", KeyAction::InsertText, 0},
    {"sech", "sech(", KeyAction::InsertText, 0},   {"csch", "csch(", KeyAction::InsertText, 0},
    {"coth", "coth(", KeyAction::InsertText, 0},   {"asech", "asech(", KeyAction::InsertText, 0},
    {"acsch", "acsch(", KeyAction::InsertText, 0}, {"acoth", "acoth(", KeyAction::InsertText, 0},
};

constexpr KeyDef kTrigAngleKeys[] = {
    {"DEG", nullptr, KeyAction::SetAngle, 0},      {"RAD", nullptr, KeyAction::SetAngle, 1},
    {"GRAD", nullptr, KeyAction::SetAngle, 2},     {"toDeg", "toDeg(", KeyAction::InsertText, 0},
    {"toRad", "toRad(", KeyAction::InsertText, 0}, {"dms", "dms(", KeyAction::InsertText, 0},
    {"rad(", "rad(", KeyAction::InsertText, 0},    {"deg(", "deg(", KeyAction::InsertText, 0},
};

constexpr KeyDef kSymGreekKeys[] = {
    {kPi, kPi, KeyAction::InsertText, 0},
    {"\xCE\xB1", "\xCE\xB1", KeyAction::InsertText, 0},
    {"\xCE\xB2", "\xCE\xB2", KeyAction::InsertText, 0},
    {"\xCE\xB3", "\xCE\xB3", KeyAction::InsertText, 0},
    {"\xCE\xB4", "\xCE\xB4", KeyAction::InsertText, 0},
    {"\xCE\xB5", "\xCE\xB5", KeyAction::InsertText, 0},
    {"\xCE\xB8", "\xCE\xB8", KeyAction::InsertText, 0},
    {"\xCE\xBB", "\xCE\xBB", KeyAction::InsertText, 0},
    {"\xCE\xBC", "\xCE\xBC", KeyAction::InsertText, 0},
    {"\xCF\x83", "\xCF\x83", KeyAction::InsertText, 0},
    {"\xCF\x86", "\xCF\x86", KeyAction::InsertText, 0},
    {"\xCF\x89", "\xCF\x89", KeyAction::InsertText, 0},
    {"\xCE\x94", "\xCE\x94", KeyAction::InsertText, 0},
    {"\xCE\xA9", "\xCE\xA9", KeyAction::InsertText, 0},
    {kTau, kTau, KeyAction::InsertText, 0},
};

constexpr KeyDef kSymOtherKeys[] = {
    {"e", "e", KeyAction::InsertText, 0}, {kInf, kInf, KeyAction::InsertText, 0},  {"x", "x", KeyAction::InsertText, 0},
    {"y", "y", KeyAction::InsertText, 0}, {"n", "n", KeyAction::InsertText, 0},    {"{", "{", KeyAction::InsertText, 0},
    {"}", "}", KeyAction::InsertText, 0}, {"[", "[", KeyAction::InsertText, 0},    {"]", "]", KeyAction::InsertText, 0},
    {"(", "(", KeyAction::InsertText, 0}, {";", ";", KeyAction::InsertText, 0},    {",", ",", KeyAction::InsertText, 0},
    {kLe, kLe, KeyAction::InsertText, 0}, {kGe, kGe, KeyAction::InsertText, 0},    {kNe, kNe, KeyAction::InsertText, 0},
    {"<", "<", KeyAction::InsertText, 0}, {">", ">", KeyAction::InsertText, 0},    {"=", "=", KeyAction::InsertText, 0},
    {"+", "+", KeyAction::InsertText, 0}, {kMinus, "-", KeyAction::InsertText, 0},
};

constexpr KeyDef kOpsCalcKeys[] = {
    {"deriv", "deriv(", KeyAction::InsertText, 0},         {"nderiv", "nderiv(", KeyAction::InsertText, 0},
    {"integral", "integral(", KeyAction::InsertText, 0},   {"sum", "sum(", KeyAction::InsertText, 0},
    {"prod", "prod(", KeyAction::InsertText, 0},           {"limit", "limit(", KeyAction::InsertText, 0},
    {"solve", "solve(", KeyAction::InsertText, 0},         {"diff", "diff(", KeyAction::InsertText, 0},
    {"integrate", "integrate(", KeyAction::InsertText, 0}, {"simplify", "simplify(", KeyAction::InsertText, 0},
    {"expand", "expand(", KeyAction::InsertText, 0},       {"factor", "factor(", KeyAction::InsertText, 0},
};

constexpr KeyDef kOpsStatKeys[] = {
    {"mean", "mean(", KeyAction::InsertText, 0},       {"median", "median(", KeyAction::InsertText, 0},
    {"mode", "mode(", KeyAction::InsertText, 0},       {"stdev", "stdev(", KeyAction::InsertText, 0},
    {"stdevp", "stdevp(", KeyAction::InsertText, 0},   {"var", "variance(", KeyAction::InsertText, 0},
    {"varp", "varp(", KeyAction::InsertText, 0},       {"sort", "sort(", KeyAction::InsertText, 0},
    {"sum", "sum(", KeyAction::InsertText, 0},         {"prod", "prod(", KeyAction::InsertText, 0},
    {"min", "min(", KeyAction::InsertText, 0},         {"max", "max(", KeyAction::InsertText, 0},
    {"linreg", "linreg(", KeyAction::InsertText, 0},   {"quadreg", "quadreg(", KeyAction::InsertText, 0},
    {"expreg", "expreg(", KeyAction::InsertText, 0},   {"logreg", "logreg(", KeyAction::InsertText, 0},
    {"corr", "corr(", KeyAction::InsertText, 0},       {"covar", "covar(", KeyAction::InsertText, 0},
    {"npdf", "normalpdf(", KeyAction::InsertText, 0},  {"ncdf", "normalcdf(", KeyAction::InsertText, 0},
    {"invnorm", "invnorm(", KeyAction::InsertText, 0}, {"bpdf", "binompdf(", KeyAction::InsertText, 0},
    {"bcdf", "binomcdf(", KeyAction::InsertText, 0},   {"rand", "rand(", KeyAction::InsertText, 0},
    {"randint", "randint(", KeyAction::InsertText, 0},
};

constexpr KeyDef kOpsMatKeys[] = {
    {"mat", "[1,2;3,4]", KeyAction::InsertText, 0}, {"det", "det(", KeyAction::InsertText, 0},
    {"inv", "inv(", KeyAction::InsertText, 0},      {"transpose", "transpose(", KeyAction::InsertText, 0},
    {"trace", "trace(", KeyAction::InsertText, 0},  {"rank", "rank(", KeyAction::InsertText, 0},
    {"rref", "rref(", KeyAction::InsertText, 0},    {"identity", "identity(", KeyAction::InsertText, 0},
    {"dim", "dim(", KeyAction::InsertText, 0},      {"rows", "rows(", KeyAction::InsertText, 0},
    {"cols", "cols(", KeyAction::InsertText, 0},    {"dot", "dot(", KeyAction::InsertText, 0},
    {"cross", "cross(", KeyAction::InsertText, 0},  {"norm", "norm(", KeyAction::InsertText, 0},
    {"solve(", "solve(", KeyAction::InsertText, 0},
};

constexpr KeyDef kOpsUnitKeys[] = {
    {"to", " to ", KeyAction::InsertText, 0},   {"convert", "convert(", KeyAction::InsertText, 0},
    {"m", "m", KeyAction::InsertText, 0},       {"km", "km", KeyAction::InsertText, 0},
    {"ft", "ft", KeyAction::InsertText, 0},     {"in", "in", KeyAction::InsertText, 0},
    {"mi", "mi", KeyAction::InsertText, 0},     {"s", "s", KeyAction::InsertText, 0},
    {"min", "min", KeyAction::InsertText, 0},   {"hr", "hr", KeyAction::InsertText, 0},
    {"kg", "kg", KeyAction::InsertText, 0},     {"g", "g", KeyAction::InsertText, 0},
    {"lb", "lb", KeyAction::InsertText, 0},     {"K", "K", KeyAction::InsertText, 0},
    {"degC", "degC", KeyAction::InsertText, 0}, {"degF", "degF", KeyAction::InsertText, 0},
    {"mol", "mol", KeyAction::InsertText, 0},   {"L", "L", KeyAction::InsertText, 0},
    {"N", "N", KeyAction::InsertText, 0},       {"J", "J", KeyAction::InsertText, 0},
    {"W", "W", KeyAction::InsertText, 0},       {"Pa", "Pa", KeyAction::InsertText, 0},
    {"V", "V", KeyAction::InsertText, 0},       {"A", "A", KeyAction::InsertText, 0},
    {"ohm", "ohm", KeyAction::InsertText, 0},   {"Hz", "Hz", KeyAction::InsertText, 0},
    {"c", "c", KeyAction::InsertText, 0},       {"G", "G", KeyAction::InsertText, 0},
    {"hbar", "hbar", KeyAction::InsertText, 0}, {"k_B", "k_B", KeyAction::InsertText, 0},
    {"N_A", "N_A", KeyAction::InsertText, 0},   {"R", "R", KeyAction::InsertText, 0},
    {"eV", "eV", KeyAction::InsertText, 0},     {"eps0", "epsilon0", KeyAction::InsertText, 0},
    {"mu0", "mu0", KeyAction::InsertText, 0},
};

constexpr KeyDef kOpsProgKeys[] = {
    {"0x", "0x", KeyAction::InsertText, 0},
    {"0b", "0b", KeyAction::InsertText, 0},
    {"0o", "0o", KeyAction::InsertText, 0},
    {"and", " and ", KeyAction::InsertText, 0},
    {"or", " or ", KeyAction::InsertText, 0},
    {"xor", " xor ", KeyAction::InsertText, 0},
    {"not", "not ", KeyAction::InsertText, 0},
    {"<<", "<<", KeyAction::InsertText, 0},
    {">>", ">>", KeyAction::InsertText, 0},
    {"shl", "shl(", KeyAction::InsertText, 0},
    {"shr", "shr(", KeyAction::InsertText, 0},
    {"rotl", "rotl(", KeyAction::InsertText, 0},
    {"rotr", "rotr(", KeyAction::InsertText, 0},
    {"hex", "hex(", KeyAction::InsertText, 0},
    {"bin", "bin(", KeyAction::InsertText, 0},
    {"oct", "oct(", KeyAction::InsertText, 0},
    {"dec", "dec(", KeyAction::InsertText, 0},
    {"prime?", "isprime(", KeyAction::InsertText, 0},
    {"nextpr", "nextprime(", KeyAction::InsertText, 0},
    {"prevpr", "prevprime(", KeyAction::InsertText, 0},
    {"modinv", "modinv(", KeyAction::InsertText, 0},
    {"modpow", "modpow(", KeyAction::InsertText, 0},
    {"gcd", "gcd(", KeyAction::InsertText, 0},
    {"lcm", "lcm(", KeyAction::InsertText, 0},
    {"pfactors", "primefactors(", KeyAction::InsertText, 0},
    {"divisors", "divisors(", KeyAction::InsertText, 0},
    {"totient", "totient(", KeyAction::InsertText, 0},
    {"primepi", "primepi(", KeyAction::InsertText, 0},
    {"fib", "fib(", KeyAction::InsertText, 0},
    {"lucas", "lucas(", KeyAction::InsertText, 0},
    {"A", "A", KeyAction::InsertText, 0},
    {"B", "B", KeyAction::InsertText, 0},
    {"C", "C", KeyAction::InsertText, 0},
    {"D", "D", KeyAction::InsertText, 0},
    {"E", "E", KeyAction::InsertText, 0},
    {"F", "F", KeyAction::InsertText, 0},
};

constexpr KeyDef kOpsFinKeys[] = {
    {"pv", "pv(", KeyAction::InsertText, 0},     {"fv", "fv(", KeyAction::InsertText, 0},
    {"pmt", "pmt(", KeyAction::InsertText, 0},   {"nper", "nper(", KeyAction::InsertText, 0},
    {"rate", "rate(", KeyAction::InsertText, 0}, {"npv", "npv(", KeyAction::InsertText, 0},
    {"irr", "irr(", KeyAction::InsertText, 0},   {"ans", "ans", KeyAction::InsertText, 0},
};

constexpr KeyDef kSymLowerKeys[] = {
    {"a", "a", KeyAction::InsertText, 0},       {"b", "b", KeyAction::InsertText, 0},
    {"c", "c", KeyAction::InsertText, 0},       {"d", "d", KeyAction::InsertText, 0},
    {"e", "e", KeyAction::InsertText, 0},       {"f", "f", KeyAction::InsertText, 0},
    {"g", "g", KeyAction::InsertText, 0},       {"h", "h", KeyAction::InsertText, 0},
    {"i", "i", KeyAction::InsertText, 0},       {"j", "j", KeyAction::InsertText, 0},
    {"k", "k", KeyAction::InsertText, 0},       {"l", "l", KeyAction::InsertText, 0},
    {"m", "m", KeyAction::InsertText, 0},       {"n", "n", KeyAction::InsertText, 0},
    {"o", "o", KeyAction::InsertText, 0},       {"p", "p", KeyAction::InsertText, 0},
    {"q", "q", KeyAction::InsertText, 0},       {"r", "r", KeyAction::InsertText, 0},
    {"s", "s", KeyAction::InsertText, 0},       {"t", "t", KeyAction::InsertText, 0},
    {"u", "u", KeyAction::InsertText, 0},       {"v", "v", KeyAction::InsertText, 0},
    {"w", "w", KeyAction::InsertText, 0},       {"x", "x", KeyAction::InsertText, 0},
    {"y", "y", KeyAction::InsertText, 0},       {"z", "z", KeyAction::InsertText, 0},
    {"ans", "ans", KeyAction::InsertText, 0},   {"theta", "theta", KeyAction::InsertText, 0},
    {"rate", "rate", KeyAction::InsertText, 0}, {"tax", "tax", KeyAction::InsertText, 0},
};

constexpr KeyDef kSymUpperKeys[] = {
    {"A", "A", KeyAction::InsertText, 0},     {"B", "B", KeyAction::InsertText, 0},
    {"C", "C", KeyAction::InsertText, 0},     {"D", "D", KeyAction::InsertText, 0},
    {"E", "E", KeyAction::InsertText, 0},     {"F", "F", KeyAction::InsertText, 0},
    {"G", "G", KeyAction::InsertText, 0},     {"H", "H", KeyAction::InsertText, 0},
    {"I", "I", KeyAction::InsertText, 0},     {"J", "J", KeyAction::InsertText, 0},
    {"K", "K", KeyAction::InsertText, 0},     {"L", "L", KeyAction::InsertText, 0},
    {"M", "M", KeyAction::InsertText, 0},     {"N", "N", KeyAction::InsertText, 0},
    {"O", "O", KeyAction::InsertText, 0},     {"P", "P", KeyAction::InsertText, 0},
    {"Q", "Q", KeyAction::InsertText, 0},     {"R", "R", KeyAction::InsertText, 0},
    {"S", "S", KeyAction::InsertText, 0},     {"T", "T", KeyAction::InsertText, 0},
    {"U", "U", KeyAction::InsertText, 0},     {"V", "V", KeyAction::InsertText, 0},
    {"W", "W", KeyAction::InsertText, 0},     {"X", "X", KeyAction::InsertText, 0},
    {"Y", "Y", KeyAction::InsertText, 0},     {"Z", "Z", KeyAction::InsertText, 0},
    {"ans", "ans", KeyAction::InsertText, 0}, {"x", "x", KeyAction::InsertText, 0},
    {"y", "y", KeyAction::InsertText, 0},     {"n", "n", KeyAction::InsertText, 0},
};

constexpr KeyDef kSymGreekLowerKeys[] = {
    {"\xCE\xB1", "\xCE\xB1", KeyAction::InsertText, 0}, {"\xCE\xB2", "\xCE\xB2", KeyAction::InsertText, 0},
    {"\xCE\xB3", "\xCE\xB3", KeyAction::InsertText, 0}, {"\xCE\xB4", "\xCE\xB4", KeyAction::InsertText, 0},
    {"\xCE\xB5", "\xCE\xB5", KeyAction::InsertText, 0}, {"\xCE\xB6", "\xCE\xB6", KeyAction::InsertText, 0},
    {"\xCE\xB7", "\xCE\xB7", KeyAction::InsertText, 0}, {"\xCE\xB8", "\xCE\xB8", KeyAction::InsertText, 0},
    {"\xCE\xB9", "\xCE\xB9", KeyAction::InsertText, 0}, {"\xCE\xBA", "\xCE\xBA", KeyAction::InsertText, 0},
    {"\xCE\xBB", "\xCE\xBB", KeyAction::InsertText, 0}, {"\xCE\xBC", "\xCE\xBC", KeyAction::InsertText, 0},
    {"\xCE\xBD", "\xCE\xBD", KeyAction::InsertText, 0}, {"\xCE\xBE", "\xCE\xBE", KeyAction::InsertText, 0},
    {"\xCE\xBF", "\xCE\xBF", KeyAction::InsertText, 0}, {"\xCF\x80", "\xCF\x80", KeyAction::InsertText, 0},
    {"\xCF\x81", "\xCF\x81", KeyAction::InsertText, 0}, {"\xCF\x83", "\xCF\x83", KeyAction::InsertText, 0},
    {"\xCF\x84", "\xCF\x84", KeyAction::InsertText, 0}, {"\xCF\x85", "\xCF\x85", KeyAction::InsertText, 0},
    {"\xCF\x86", "\xCF\x86", KeyAction::InsertText, 0}, {"\xCF\x87", "\xCF\x87", KeyAction::InsertText, 0},
    {"\xCF\x88", "\xCF\x88", KeyAction::InsertText, 0}, {"\xCF\x89", "\xCF\x89", KeyAction::InsertText, 0},
    {"ans", "ans", KeyAction::InsertText, 0},
};

constexpr KeyDef kSymGreekUpperKeys[] = {
    {"\xCE\x91", "\xCE\x91", KeyAction::InsertText, 0}, {"\xCE\x92", "\xCE\x92", KeyAction::InsertText, 0},
    {"\xCE\x93", "\xCE\x93", KeyAction::InsertText, 0}, {"\xCE\x94", "\xCE\x94", KeyAction::InsertText, 0},
    {"\xCE\x95", "\xCE\x95", KeyAction::InsertText, 0}, {"\xCE\x96", "\xCE\x96", KeyAction::InsertText, 0},
    {"\xCE\x97", "\xCE\x97", KeyAction::InsertText, 0}, {"\xCE\x98", "\xCE\x98", KeyAction::InsertText, 0},
    {"\xCE\x99", "\xCE\x99", KeyAction::InsertText, 0}, {"\xCE\x9A", "\xCE\x9A", KeyAction::InsertText, 0},
    {"\xCE\x9B", "\xCE\x9B", KeyAction::InsertText, 0}, {"\xCE\x9C", "\xCE\x9C", KeyAction::InsertText, 0},
    {"\xCE\x9D", "\xCE\x9D", KeyAction::InsertText, 0}, {"\xCE\x9E", "\xCE\x9E", KeyAction::InsertText, 0},
    {"\xCE\x9F", "\xCE\x9F", KeyAction::InsertText, 0}, {"\xCE\xA0", "\xCE\xA0", KeyAction::InsertText, 0},
    {"\xCE\xA1", "\xCE\xA1", KeyAction::InsertText, 0}, {"\xCE\xA3", "\xCE\xA3", KeyAction::InsertText, 0},
    {"\xCE\xA4", "\xCE\xA4", KeyAction::InsertText, 0}, {"\xCE\xA5", "\xCE\xA5", KeyAction::InsertText, 0},
    {"\xCE\xA6", "\xCE\xA6", KeyAction::InsertText, 0}, {"\xCE\xA7", "\xCE\xA7", KeyAction::InsertText, 0},
    {"\xCE\xA8", "\xCE\xA8", KeyAction::InsertText, 0}, {"\xCE\xA9", "\xCE\xA9", KeyAction::InsertText, 0},
};

constexpr KeyDef kSymConstKeys[] = {
    {kPi, kPi, KeyAction::InsertText, 0},
    {kTau, kTau, KeyAction::InsertText, 0},
    {"e", "e", KeyAction::InsertText, 0},
    {kInf, kInf, KeyAction::InsertText, 0},
    {"i", "i", KeyAction::InsertText, 0},
    {"true", "true", KeyAction::InsertText, 0},
    {"false", "false", KeyAction::InsertText, 0},
    {"c", "c", KeyAction::InsertText, 0},
    {"G", "G", KeyAction::InsertText, 0},
    {"grav", "gravity", KeyAction::InsertText, 0},
    {"hbar", "hbar", KeyAction::InsertText, 0},
    {"k_B", "k_B", KeyAction::InsertText, 0},
    {"N_A", "N_A", KeyAction::InsertText, 0},
    {"R", "R", KeyAction::InsertText, 0},
    {"eV", "eV", KeyAction::InsertText, 0},
    {"eps0", "epsilon0", KeyAction::InsertText, 0},
    {"mu0", "mu0", KeyAction::InsertText, 0},
    {"alpha", "alpha", KeyAction::InsertText, 0},
    {"m_e", "m_e", KeyAction::InsertText, 0},
    {"m_p", "m_p", KeyAction::InsertText, 0},
    {"ans", "ans", KeyAction::InsertText, 0},
    {"\xC2\xB0"
     "C",
     "degC", KeyAction::InsertText, 0},
    {"\xC2\xB0"
     "F",
     "degF", KeyAction::InsertText, 0},
    {"m/s", "m/s", KeyAction::InsertText, 0},
    {"km/h", "km/h", KeyAction::InsertText, 0},
};

constexpr KeyDef kSymDelimKeys[] = {
    {"(", "(", KeyAction::InsertText, 0}, {"(", "(", KeyAction::InsertText, 0},
    {")", ")", KeyAction::InsertText, 0}, {")", ")", KeyAction::InsertText, 0},
    {"[", "[", KeyAction::InsertText, 0}, {"]", "]", KeyAction::InsertText, 0},
    {"{", "{", KeyAction::InsertText, 0}, {"}", "}", KeyAction::InsertText, 0},
    {";", ";", KeyAction::InsertText, 0}, {",", ",", KeyAction::InsertText, 0},
    {":", ":", KeyAction::InsertText, 0}, {"_", "_", KeyAction::InsertText, 0},
    {".", ".", KeyAction::InsertText, 0}, {"ans", "ans", KeyAction::InsertText, 0},
    {"x", "x", KeyAction::InsertText, 0},
};

constexpr KeyDef kSymRelKeys[] = {
    {"=", "=", KeyAction::InsertText, 0},       {"<", "<", KeyAction::InsertText, 0},
    {">", ">", KeyAction::InsertText, 0},       {kLe, kLe, KeyAction::InsertText, 0},
    {kGe, kGe, KeyAction::InsertText, 0},       {kNe, kNe, KeyAction::InsertText, 0},
    {"and", "and", KeyAction::InsertText, 0},   {"or", "or", KeyAction::InsertText, 0},
    {"xor", "xor", KeyAction::InsertText, 0},   {"not", "not", KeyAction::InsertText, 0},
    {"true", "true", KeyAction::InsertText, 0}, {"false", "false", KeyAction::InsertText, 0},
    {"ans", "ans", KeyAction::InsertText, 0},   {"x", "x", KeyAction::InsertText, 0},
    {"y", "y", KeyAction::InsertText, 0},
};

constexpr KeyDef kFuncKeys[] = {
    {"SOLVE", "solve(", KeyAction::InsertText, 0},   {"GRAPH", nullptr, KeyAction::OpenGraph, 0},
    {"HISTORY", nullptr, KeyAction::OpenHistory, 0}, {"VARS", nullptr, KeyAction::OpenVars, 0},
    {"FUNCS", nullptr, KeyAction::OpenFuncs, 0},     {"HELP", nullptr, KeyAction::OpenHelp, 0},
    {"CLEAR", nullptr, KeyAction::Clear, 0},         {"BACK", nullptr, KeyAction::Back, 0},
};

constexpr KeyDef kFuncDefKeys[] = {
    {"f(x)=", "f(x)=", KeyAction::InsertText, 0}, {"g(x)=", "g(x)=", KeyAction::InsertText, 0},
    {"h(x)=", "h(x)=", KeyAction::InsertText, 0}, {"f(x,y)=", "f(x,y)=", KeyAction::InsertText, 0},
    {"VARS", nullptr, KeyAction::OpenVars, 0},    {"FUNCS", nullptr, KeyAction::OpenFuncs, 0},
    {"CLEAR", nullptr, KeyAction::Clear, 0},      {"HELP", nullptr, KeyAction::OpenHelp, 0},
};

constexpr KeyDef kFuncFormatKeys[] = {
    {"AUTO", nullptr, KeyAction::SetNumberFormat, 0}, {"FRAC", nullptr, KeyAction::SetNumberFormat, 5},
    {"FIX", nullptr, KeyAction::SetNumberFormat, 1},  {"SCI", nullptr, KeyAction::SetNumberFormat, 2},
    {"ENG", nullptr, KeyAction::SetNumberFormat, 3},  {"DEC", nullptr, KeyAction::SetNumberBase, 0},
    {"HEX", nullptr, KeyAction::SetNumberBase, 1},    {"BIN", nullptr, KeyAction::SetNumberBase, 2},
    {"OCT", nullptr, KeyAction::SetNumberBase, 3},    {"DIG+", nullptr, KeyAction::StepDigits, 1},
    {"DIG-", nullptr, KeyAction::StepDigits, 0},      {"POLAR", nullptr, KeyAction::ToggleComplex, 0},
    {"BIT", nullptr, KeyAction::ToggleBitWidth, 0},   {"DEG", nullptr, KeyAction::SetAngle, 0},
    {"1/x", "1/", KeyAction::InsertText, 0},
};

constexpr KeyDef kFuncHelpKeys[] = {
    {"HELP", nullptr, KeyAction::OpenHelp, 0},  {"SYNTAX", nullptr, KeyAction::OpenHelp, 1},
    {"UNITS", nullptr, KeyAction::OpenHelp, 4}, {"MATRIX", nullptr, KeyAction::OpenHelp, 5},
    {"STATS", nullptr, KeyAction::OpenHelp, 6}, {"CAS", nullptr, KeyAction::OpenHelp, 7},
    {"GRAPH", nullptr, KeyAction::OpenHelp, 8}, {"BACK", nullptr, KeyAction::Back, 0},
};

constexpr KeyGroup kNumGroups[] = {{"MAIN", kNumKeys, 5, 7}};
constexpr KeyGroup kOpsGroups[] = {
    {"BASIC", kOpsKeys, 5, 7},  {"CALC", kOpsCalcKeys, 4, 3},  {"STAT", kOpsStatKeys, 5, 5},
    {"MAT", kOpsMatKeys, 5, 3}, {"UNITS", kOpsUnitKeys, 5, 7}, {"PROG", kOpsProgKeys, 6, 6},
    {"FIN", kOpsFinKeys, 4, 2},
};
constexpr KeyGroup kTrigGroups[] = {
    {"CIRC", kTrigCircKeys, 5, 3}, {"HYPER", kTrigHyperKeys, 4, 3}, {"ANGLE", kTrigAngleKeys, 4, 2}};
constexpr KeyGroup kSymGroups[] = {{"abc", kSymLowerKeys, 5, 6},
                                   {"ABC", kSymUpperKeys, 5, 6},
                                   {"\xCE\xB1\xCE\xB2\xCE\xB3", kSymGreekLowerKeys, 5, 5},
                                   {"\xCE\x91\xCE\x92\xCE\x93", kSymGreekUpperKeys, 4, 6},
                                   {"CONST", kSymConstKeys, 5, 5},
                                   {"DELIM", kSymDelimKeys, 5, 3},
                                   {"REL", kSymRelKeys, 5, 3}};
constexpr KeyGroup kFuncGroups[] = {{"ACTIONS", kFuncKeys, 2, 4},
                                    {"DEFS", kFuncDefKeys, 2, 4},
                                    {"FORMAT", kFuncFormatKeys, 5, 3},
                                    {"HELP", kFuncHelpKeys, 2, 4}};

constexpr KeyTab kTabs[static_cast<int>(CalcPage::Count)] = {
    {kNumGroups, 1},
    {kOpsGroups, static_cast<uint8_t>(sizeof(kOpsGroups) / sizeof(kOpsGroups[0]))},
    {kTrigGroups, static_cast<uint8_t>(sizeof(kTrigGroups) / sizeof(kTrigGroups[0]))},
    {kSymGroups, static_cast<uint8_t>(sizeof(kSymGroups) / sizeof(kSymGroups[0]))},
    {kFuncGroups, static_cast<uint8_t>(sizeof(kFuncGroups) / sizeof(kFuncGroups[0]))},
};

inline const KeyTab& keyTab(const CalcPage page) { return kTabs[static_cast<int>(page)]; }

inline const KeyGroup& keyGroup(const CalcPage page, const int innerIndex) {
  const KeyTab& tab = keyTab(page);
  int index = innerIndex;
  if (index < 0) index = 0;
  if (index >= static_cast<int>(tab.count)) index = static_cast<int>(tab.count) - 1;
  return tab.groups[index];
}

inline const KeyPage& keyPage(const CalcPage page) { return keyGroup(page, 0); }

inline int keyCount(const KeyGroup& group) { return static_cast<int>(group.cols) * static_cast<int>(group.rows); }

}  // namespace calc
