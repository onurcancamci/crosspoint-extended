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
  OpenHelp,
  Back,
  SetAngle,
  CycleAngle,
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

constexpr KeyDef kFuncKeys[] = {
    {"SOLVE", "solve(", KeyAction::InsertText, 0},     {"GRAPH", nullptr, KeyAction::OpenGraph, 0},
    {"HISTORY", nullptr, KeyAction::OpenHistory, 0},   {"VARS", nullptr, KeyAction::OpenVars, 0},
    {"ANGLE: DEG", nullptr, KeyAction::CycleAngle, 0}, {"HELP", nullptr, KeyAction::OpenHelp, 0},
    {"CLEAR", nullptr, KeyAction::Clear, 0},           {"BACK", nullptr, KeyAction::Back, 0},
};

constexpr KeyGroup kNumGroups[] = {{"MAIN", kNumKeys, 5, 7}};
constexpr KeyGroup kOpsGroups[] = {{"BASIC", kOpsKeys, 5, 7}};
constexpr KeyGroup kTrigGroups[] = {
    {"CIRC", kTrigCircKeys, 5, 3}, {"HYPER", kTrigHyperKeys, 4, 3}, {"ANGLE", kTrigAngleKeys, 4, 2}};
constexpr KeyGroup kSymGroups[] = {{"GREEK", kSymGreekKeys, 5, 3}, {"SYMBOLS", kSymOtherKeys, 5, 4}};
constexpr KeyGroup kFuncGroups[] = {{"ACTIONS", kFuncKeys, 2, 4}};

constexpr KeyTab kTabs[static_cast<int>(CalcPage::Count)] = {
    {kNumGroups, 1}, {kOpsGroups, 1}, {kTrigGroups, 3}, {kSymGroups, 2}, {kFuncGroups, 1},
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
