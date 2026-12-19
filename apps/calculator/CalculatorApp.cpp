#include "CalculatorApp.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

#include "CalcFormat.h"

#ifdef SIMULATOR
// The simulator links all bundled apps into one binary, so each app needs unique
// symbol names for its metadata and entry point.
#define cp_app_metadata sim_calculator_metadata
#define cp_app_entry sim_calculator_entry
// Namespace-scope const objects have internal linkage in C++; declare the
// renamed metadata extern so SimulatorApps.cpp can reference it.
extern "C" const cp_app_metadata_t sim_calculator_metadata;
#endif

CP_APP_METADATA("calculator", "Calculator", 1, CP_HOST_ABI_VERSION);

namespace c = calc;

namespace {

constexpr int kTabCount = 5;
constexpr const char* kTabLabels[kTabCount] = {"NUM", "OPS", "TRIG", "SYM", "FUNC"};
constexpr int kKeyFonts[] = {c::kFont10Bold, c::kFont8Bold, c::kFont8, c::kFont6};
constexpr int kInnerTabFonts[] = {c::kFont8Bold, c::kFont8, c::kFont6};
constexpr int kResultFonts[] = {c::kFont10Bold, c::kFont8Bold, c::kFont8, c::kFont6};
constexpr int kHistoryTextFonts[] = {c::kFont8, c::kFont6};
constexpr int kHelpFonts[] = {c::kFont8, c::kFont6};

constexpr int kHelpPageCount = 10;
constexpr const char* kHelpPages[kHelpPageCount][5] = {
    {"TEXT CALCULATOR", "Type expressions with the keypad.", "Use the left arrows to move the cursor.",
     "ENTER evaluates. Back returns to Apps.", "Inner tabs switch keypad pages."},
    {"OPERATORS", "+ - * / ^ ! % << >> and or xor not", "Implicit multiplication: 2pi, 2(3+4)",
     "Relations: < > <= >= != true/false", "Unary minus: -2^2 = -4"},
    {"FUNCTIONS", "sqrt(81)  log(100)  ln(e)  sin(30)", "Angle mode: DEG / RAD / GRAD",
     "Variables: x, rate, theta; a = 5", "ans is the last result."},
    {"SOLVE AND CALCULUS", "solve(x^2 - 4 = 0, x)", "solve(x^2 - 4 < 0, x) gives intervals", "deriv(sin(x), x, 0)",
     "integral(x^2, x, 0, 3)  limit(sin(x)/x, x, 0)"},
    {"UNITS AND CONSTANTS", "5 m to ft   100 km/h to m/s", "25 degC to degF   convert(5,m,ft)",
     "Units: m kg s A K mol cd and prefixes", "Constants: c G hbar k_B N_A R eV"},
    {"MATRICES AND LISTS", "[1, 2; 3, 4]  {1, 2, 3}", "det  inv  transpose  trace  rank  rref",
     "identity  dim  rows  cols  dot  cross  norm", "mean  median  stdev  linreg  normalcdf"},
    {"STATS AND FINANCE", "mean({1,2,3,4})  stdev({1,2,3})", "linreg({1,2,3},{2,4,6}) -> {m, b}",
     "normalcdf(0,1,0,1)  binompdf(k,n,p)", "pv fv pmt nper rate npv irr"},
    {"CAS AND SYMBOLS", "simplify(x + 0)  expand((x+1)^2)", "factor(x^2 - 1)  diff(x^3, x)", "integrate(x^2, x)",
     "Unsupported integrals report an error."},
    {"GRAPH", "y = f(x); x = g(y); (x(t), y(t))", "r = 1 + cos(theta)", "x^2 + y^2 = 25; x^2 - 4 < 0",
     "TABLE, TRACE, ANALYZE, FIT controls"},
    {"LIMITS", "Exact rationals use signed 64-bit p/q.", "Matrices up to 99x99, lists up to 999 entries.",
     "CAS trees and solver budgets are bounded.", "Errors never crash the calculator."},
};

int textWidth(const calc::CalcCanvas& canvas, const int fontId, const char* text) {
  return canvas.getTextWidth(fontId, text);
}

// Chooses the largest font that fits; when even the smallest overflows, copies
// a UTF-8-safe prefix with an ellipsis into `scratch`.
const char* fitText(const calc::CalcCanvas& canvas, const char* text, const int maxWidth, const int* fonts,
                    const int fontCount, int& fontId, char* scratch, const size_t scratchSize) {
  for (int i = 0; i < fontCount; ++i) {
    if (textWidth(canvas, fonts[i], text) <= maxWidth) {
      fontId = fonts[i];
      return text;
    }
  }
  fontId = fonts[fontCount - 1];
  if (scratchSize < 8 || text == nullptr) return "";
  const int length = static_cast<int>(std::strlen(text));
  size_t used = 0;
  while (used < scratchSize - 5 && static_cast<int>(used) < length) {
    const int bytes = c::utf8CodepointBytes(text, length, static_cast<int>(used));
    if (bytes <= 0 || used + static_cast<size_t>(bytes) > scratchSize - 5) break;
    std::memcpy(scratch + used, text + used, static_cast<size_t>(bytes));
    used += static_cast<size_t>(bytes);
  }
  scratch[used] = '\0';
  const char* ellipsis = "\xE2\x80\xA6";
  while (used > 0 && textWidth(canvas, fontId, scratch) + textWidth(canvas, fontId, ellipsis) > maxWidth) {
    used = static_cast<size_t>(c::utf8PreviousBoundary(scratch, static_cast<int>(used)));
    scratch[used] = '\0';
  }
  if (textWidth(canvas, fontId, scratch) + textWidth(canvas, fontId, ellipsis) <= maxWidth && used + 4 < scratchSize) {
    std::memcpy(scratch + used, ellipsis, 4);
  }
  return scratch;
}

void drawCenteredInBox(calc::CalcCanvas& canvas, const c::CalcRect& box, const char* text, const bool black,
                       const int* fonts, const int fontCount) {
  if (text == nullptr || text[0] == '\0') return;
  int fontId = fonts[fontCount - 1];
  char scratch[136];
  const char* fitted = fitText(canvas, text, box.w - 6, fonts, fontCount, fontId, scratch, sizeof(scratch));
  if (fitted[0] == '\0') return;
  const int width = textWidth(canvas, fontId, fitted);
  const int x = box.x + (box.w - width) / 2;
  canvas.drawTextCentered(fontId, x, box.y, box.h, fitted, black);
}

void drawLeftInBox(calc::CalcCanvas& canvas, const c::CalcRect& box, const int leftPad, const char* text,
                   const bool black, const int* fonts, const int fontCount) {
  if (text == nullptr || text[0] == '\0') return;
  int fontId = fonts[fontCount - 1];
  char scratch[136];
  const char* fitted = fitText(canvas, text, box.w - leftPad * 2, fonts, fontCount, fontId, scratch, sizeof(scratch));
  if (fitted[0] == '\0') return;
  canvas.drawTextCentered(fontId, box.x + leftPad, box.y, box.h, fitted, black);
}

void drawArrowGlyph(calc::CalcCanvas& canvas, const c::CalcRect& box, const int direction) {
  const int cx = box.x + box.w / 2;
  const int cy = box.y + box.h / 2;
  constexpr int kArm = 8;
  constexpr int kSpan = 16;
  for (int i = 0; i < kSpan; ++i) {
    const int half = (kArm * (i + 1)) / kSpan;
    switch (direction) {
      case 0:  // up
        canvas.fillRect(cx - half, cy - kSpan / 2 + i, half * 2 + 1, 1, true);
        break;
      case 1:  // down
        canvas.fillRect(cx - half, cy + kSpan / 2 - i, half * 2 + 1, 1, true);
        break;
      case 2:  // left
        canvas.fillRect(cx - kSpan / 2 + i, cy - half, 1, half * 2 + 1, true);
        break;
      default:  // right
        canvas.fillRect(cx + kSpan / 2 - i, cy - half, 1, half * 2 + 1, true);
        break;
    }
  }
}

void copyBoundedUtf8(char* destination, const size_t capacity, const char* source) {
  if (destination == nullptr || capacity == 0) return;
  destination[0] = '\0';
  if (source == nullptr) return;
  const int length = static_cast<int>(std::strlen(source));
  size_t used = 0;
  while (static_cast<int>(used) < length) {
    const int bytes = c::utf8CodepointBytes(source, length, static_cast<int>(used));
    if (bytes <= 0 || used + static_cast<size_t>(bytes) >= capacity) break;
    std::memcpy(destination + used, source + used, static_cast<size_t>(bytes));
    used += static_cast<size_t>(bytes);
  }
  destination[used] = '\0';
}

void copySpanBounded(char* destination, const size_t capacity, const char* source, const int start, const int length) {
  if (destination == nullptr || capacity == 0) return;
  destination[0] = '\0';
  if (source == nullptr || length <= 0) return;
  size_t used = 0;
  int pos = 0;
  while (pos < length) {
    const int bytes = c::utf8CodepointBytes(source, length, pos);
    if (bytes <= 0 || used + static_cast<size_t>(bytes) >= capacity) break;
    std::memcpy(destination + used, source + start + pos, static_cast<size_t>(bytes));
    used += static_cast<size_t>(bytes);
    pos += bytes;
  }
  destination[used] = '\0';
}

void drawDottedLine(calc::CalcCanvas& canvas, const double x0, const double y0, const double x1, const double y1) {
  const int ix0 = static_cast<int>(std::lround(x0));
  const int iy0 = static_cast<int>(std::lround(y0));
  const int ix1 = static_cast<int>(std::lround(x1));
  const int iy1 = static_cast<int>(std::lround(y1));
  const int dx = ix1 - ix0;
  const int dy = iy1 - iy0;
  const int steps = std::max(std::abs(dx), std::abs(dy));
  if (steps <= 0) return;
  for (int i = 0; i <= steps; i += 6) {
    const int x = ix0 + dx * i / steps;
    const int y = iy0 + dy * i / steps;
    canvas.fillRect(x, y, 2, 2, true);
  }
}

bool evaluateGraphScalar(const char* text, const int length, c::Ast& ast, c::EvalContext& context, double& value) {
  c::ParsedStatement statement;
  if (!c::parseStatement(text, length, ast, statement) || statement.kind != c::StatementKind::Expression) return false;
  c::ErrorInfo error;
  return c::evaluateNode(ast, statement.root, context, value, error) && std::isfinite(value);
}

bool readSequenceSetup(const c::GraphPlotInfo& info, const char* graphExpr, c::Ast& boundsAst, c::EvalContext& context,
                       char* variable, const size_t variableSize, double& start, double& end) {
  const int varLength =
      info.exprLength[1] < static_cast<int>(variableSize) - 1 ? info.exprLength[1] : static_cast<int>(variableSize) - 1;
  std::memcpy(variable, graphExpr + info.exprStart[1], static_cast<size_t>(varLength));
  variable[varLength] = '\0';
  if (!evaluateGraphScalar(graphExpr + info.exprStart[2], info.exprLength[2], boundsAst, context, start)) return false;
  if (!evaluateGraphScalar(graphExpr + info.exprStart[3], info.exprLength[3], boundsAst, context, end)) return false;
  if (start > end || end - start > 512.0) return false;
  return true;
}

void formatWindowLine(const c::CalcConfig& config, char* line, const size_t size) {
  char xmin[24];
  char xmax[24];
  char ymin[24];
  char ymax[24];
  c::formatNumber(config.xmin, xmin, sizeof(xmin), 6);
  c::formatNumber(config.xmax, xmax, sizeof(xmax), 6);
  c::formatNumber(config.ymin, ymin, sizeof(ymin), 6);
  c::formatNumber(config.ymax, ymax, sizeof(ymax), 6);
  std::snprintf(line, size, "X: %s .. %s    Y: %s .. %s", xmin, xmax, ymin, ymax);
}

}  // namespace

CalculatorApp::CalculatorApp(freeink::ui::DisplayTarget& displayTarget) : canvas_(displayTarget) {}

int CalculatorApp::run() {
  initialize();
  while (!cp_exit_requested()) {
    if (updateRequested_) {
      render();
      updateRequested_ = false;
    }
    if (cp_exit_requested()) break;
    const cpapp::InputState input = cpapp::pollInput();
    handleInput(input);
    if (!updateRequested_) cp_delay_ms(20);
  }
  saveNow();
  historyStorage_.release();
  history_ = nullptr;
  return 0;
}

void CalculatorApp::initialize() {
  c::ensureStorage();
  layout_ = c::makeLayout(canvas_.getScreenWidth(), canvas_.getScreenHeight());

  const c::FontMetrics metrics = c::metricsFor(c::kFont10);
  const int advance = metrics.advanceX > 0 ? metrics.advanceX : 13;
  const int columns = c::editorTextWidth(layout_) / advance;
  editor_.setColumns(columns);
  editor_.clear();

  config_ = c::CalcConfig{};
  c::loadConfig(config_);
  context_.reset();
  context_.angleMode = config_.angleMode;
  context_.format = config_.format;
  uint32_t seed = static_cast<uint32_t>(cpapp::millis()) * 2654435761u + 1u;
  context_.rngState = seed != 0 ? seed : 1u;
  c::loadVars(context_, ast_, engineResult_);

  history_ = nullptr;
  historyCount_ = 0;
  historyLoadFailed_ = false;
  if (historyStorage_.allocate(c::kMaxHistoryEntries)) {
    history_ = historyStorage_.data();
    const int loaded = c::loadHistory(history_, c::kMaxHistoryEntries);
    if (loaded < 0) {
      historyLoadFailed_ = true;
    } else {
      historyCount_ = loaded;
    }
  }
  historyScroll_ = 0;
  varsScroll_ = 0;
  funcsScroll_ = 0;
  tableScroll_ = 0;
  helpPage_ = 0;
  activeCurve_ = 0;
  graphStatus_[0] = '\0';
  page_ = c::CalcPage::Num;
  innerIndex_ = 0;
  screen_ = Screen::Main;
  resultLine_[0] = '\0';
  heldArrow_ = 0xFF;
  requestUpdate();
}

void CalculatorApp::saveNow() {
  config_.angleMode = context_.angleMode;
  config_.format = context_.format;
  c::saveConfig(config_);
  if (history_ != nullptr && !historyLoadFailed_) c::saveHistory(history_, historyCount_);
  c::saveVars(context_);
}

const char* CalculatorApp::currentAngleLabel() const {
  switch (context_.angleMode) {
    case c::AngleMode::Degrees:
      return "DEG";
    case c::AngleMode::Radians:
      return "RAD";
    case c::AngleMode::Gradians:
      return "GRAD";
  }
  return "DEG";
}

const char* CalculatorApp::keyLabel(const c::KeyDef& key, char* buffer, const size_t size) const {
  if (key.action == c::KeyAction::CycleAngle) {
    std::snprintf(buffer, size, "ANGLE: %s", currentAngleLabel());
    return buffer;
  }
  if (key.action == c::KeyAction::ToggleBitWidth) {
    std::snprintf(buffer, size, "%uBIT", static_cast<unsigned>(context_.format.bitWidth));
    return buffer;
  }
  return key.label;
}

void CalculatorApp::insertToken(const char* token) {
  if (token == nullptr) return;
  if (!editor_.insert(token)) {
    showError(c::CalcError::TooComplex);
    return;
  }
  requestUpdate();
}

void CalculatorApp::showError(const c::CalcError code) {
  std::snprintf(resultLine_, sizeof(resultLine_), "ERR: %s", c::errorText(code));
}

void CalculatorApp::addHistory(const char* expression, const char* result) {
  if (history_ == nullptr) return;
  if (historyCount_ < c::kMaxHistoryEntries) ++historyCount_;
  for (int i = historyCount_ - 1; i > 0; --i) history_[i] = history_[i - 1];
  copyBoundedUtf8(history_[0].expression, sizeof(history_[0].expression), expression);
  copyBoundedUtf8(history_[0].result, sizeof(history_[0].result), result);
  historyScroll_ = 0;
}

void CalculatorApp::evaluateInput() {
  if (editor_.length() == 0) return;
  const bool ok = c::evaluateStatement(editor_.text(), editor_.length(), context_, ast_, engineResult_);
  if (!ok) {
    showError(engineResult_.error.code);
    requestUpdate();
    return;
  }
  if (engineResult_.kind == c::StatementKind::FunctionDefinition) {
    const char* name = engineResult_.assignName[0] != '\0' ? engineResult_.assignName : "f";
    std::snprintf(resultLine_, sizeof(resultLine_), "DEFINED %s", name);
    addHistory(editor_.text(), resultLine_);
    requestUpdate();
    return;
  }
  if (engineResult_.kind == c::StatementKind::Solve) {
    if (engineResult_.resultValue.kind != c::ValueKind::Invalid) {
      char formatted[48];
      if (c::formatValue(engineResult_.resultValue, &context_.workspace, formatted, sizeof(formatted),
                         context_.format) <= 0) {
        std::snprintf(formatted, sizeof(formatted), "?");
      }
      const char* name = engineResult_.rootVariableNames[0][0] != '\0' ? engineResult_.rootVariableNames[0] : "X";
      std::snprintf(resultLine_, sizeof(resultLine_), "%s = %s", name, formatted);
    } else if (engineResult_.intervalCount > 0) {
      char name[32] = "x";
      if (engineResult_.rootVariableNames[0][0] != '\0') {
        std::snprintf(name, sizeof(name), "%s", engineResult_.rootVariableNames[0]);
      } else if (engineResult_.rootVariables[0] != 0) {
        const int bytes = c::utf8EncodeCodepoint(engineResult_.rootVariables[0], name);
        name[bytes] = '\0';
      }
      int used = std::snprintf(resultLine_, sizeof(resultLine_), "%s in ", name);
      for (int i = 0; i < engineResult_.intervalCount && used > 0 && static_cast<size_t>(used) < sizeof(resultLine_);
           ++i) {
        const c::SolveInterval& interval = engineResult_.intervals[i];
        char lo[32];
        char hi[32];
        c::formatNumber(interval.lo, lo, sizeof(lo), context_.format);
        c::formatNumber(interval.hi, hi, sizeof(hi), context_.format);
        const int written =
            std::snprintf(resultLine_ + used, sizeof(resultLine_) - static_cast<size_t>(used), "%s%c%s, %s%c",
                          i == 0 ? "" : " U ", interval.loClosed ? '[' : '(', lo, hi, interval.hiClosed ? ']' : ')');
        if (written <= 0 || static_cast<size_t>(written) >= sizeof(resultLine_) - static_cast<size_t>(used)) break;
        used += written;
      }
    } else if (engineResult_.rootCount == 0 && engineResult_.complexRootCount == 0) {
      char lo[40];
      char hi[40];
      c::formatNumber(engineResult_.solveLo, lo, sizeof(lo), context_.format);
      c::formatNumber(engineResult_.solveHi, hi, sizeof(hi), context_.format);
      std::snprintf(resultLine_, sizeof(resultLine_), "NO ROOTS IN [%s, %s]", lo, hi);
    } else if (engineResult_.rootVariableCount > 1) {
      int used = 0;
      for (int i = 0; i < engineResult_.rootCount && i < engineResult_.rootVariableCount; ++i) {
        char name[40] = {'x', '\0'};
        if (engineResult_.rootVariableNames[i][0] != '\0') {
          std::snprintf(name, sizeof(name), "%s", engineResult_.rootVariableNames[i]);
        } else {
          const int bytes = c::utf8EncodeCodepoint(engineResult_.rootVariables[i], name);
          name[bytes] = '\0';
        }
        char number[40];
        c::formatNumber(engineResult_.roots[i], number, sizeof(number), context_.format);
        if (used >= static_cast<int>(sizeof(resultLine_))) break;
        const int written = std::snprintf(resultLine_ + used, sizeof(resultLine_) - static_cast<size_t>(used),
                                          "%s%s = %s", i == 0 ? "" : ", ", name, number);
        if (written <= 0 || static_cast<size_t>(written) >= sizeof(resultLine_) - static_cast<size_t>(used)) break;
        used += written;
      }
    } else {
      char name[40] = {'x', '\0'};
      if (engineResult_.rootVariableNames[0][0] != '\0') {
        std::snprintf(name, sizeof(name), "%s", engineResult_.rootVariableNames[0]);
      } else if (engineResult_.rootVariableCount > 0 && engineResult_.rootVariables[0] != 0) {
        const int bytes = c::utf8EncodeCodepoint(engineResult_.rootVariables[0], name);
        name[bytes] = '\0';
      }
      int used = std::snprintf(resultLine_, sizeof(resultLine_), "%s = ", name);
      bool first = true;
      for (int i = 0; i < engineResult_.rootCount && used > 0 && static_cast<size_t>(used) < sizeof(resultLine_); ++i) {
        char number[40];
        c::formatNumber(engineResult_.roots[i], number, sizeof(number), context_.format);
        const int written = std::snprintf(resultLine_ + used, sizeof(resultLine_) - static_cast<size_t>(used), "%s%s",
                                          first ? "" : ", ", number);
        if (written <= 0 || static_cast<size_t>(written) >= sizeof(resultLine_) - static_cast<size_t>(used)) break;
        used += written;
        first = false;
      }
      for (int i = 0; i < engineResult_.complexRootCount && used > 0 && static_cast<size_t>(used) < sizeof(resultLine_);
           ++i) {
        char number[48];
        c::formatComplex(engineResult_.complexRoots[i], number, sizeof(number), context_.format);
        const int written = std::snprintf(resultLine_ + used, sizeof(resultLine_) - static_cast<size_t>(used), "%s%s",
                                          first ? "" : ", ", number);
        if (written <= 0 || static_cast<size_t>(written) >= sizeof(resultLine_) - static_cast<size_t>(used)) break;
        used += written;
        first = false;
      }
    }
    addHistory(editor_.text(), resultLine_);
    requestUpdate();
    return;
  }
  char formatted[80];
  if (c::formatValue(engineResult_.resultValue, &context_.workspace, formatted, sizeof(formatted), context_.format) <=
      0) {
    if (c::formatNumber(engineResult_.value, formatted, sizeof(formatted), context_.format) == 0) {
      std::snprintf(formatted, sizeof(formatted), "0");
    }
  }
  if (engineResult_.kind == c::StatementKind::Assignment) {
    char name[40];
    if (engineResult_.assignName[0] != '\0') {
      std::snprintf(name, sizeof(name), "%s", engineResult_.assignName);
    } else {
      const int bytes = c::utf8EncodeCodepoint(engineResult_.assignSymbol, name);
      name[bytes] = '\0';
    }
    std::snprintf(resultLine_, sizeof(resultLine_), "%s = %s", name, formatted);
  } else {
    std::snprintf(resultLine_, sizeof(resultLine_), "= %s", formatted);
  }
  addHistory(editor_.text(), resultLine_);
  requestUpdate();
}

void CalculatorApp::moveCursorByArrow(const int arrow) {
  switch (arrow) {
    case 0:
      editor_.moveUp();
      break;
    case 1:
      editor_.moveDown();
      break;
    case 2:
      editor_.moveLeft();
      break;
    case 3:
      editor_.moveRight();
      break;
    default:
      break;
  }
}

void CalculatorApp::placeCursorAt(const int x, const int y) {
  const int row = (y - (layout_.editorBox.y + 8)) / c::editorRowHeight();
  if (row < 0 || row >= c::kEditorVisibleRows) return;
  const c::FontMetrics metrics = c::metricsFor(c::kFont10);
  const int advance = metrics.advanceX > 0 ? metrics.advanceX : 13;
  int column = (x - c::editorTextX(layout_) + advance / 2) / advance;
  if (column < 0) column = 0;
  editor_.moveCursorTo(editor_.viewportRow() + row, column);
}

void CalculatorApp::activateKey(const c::KeyDef& key) {
  switch (key.action) {
    case c::KeyAction::InsertText:
      insertToken(key.insert);
      return;
    case c::KeyAction::Delete:
      editor_.backspace();
      requestUpdate();
      return;
    case c::KeyAction::Clear:
      editor_.clear();
      resultLine_[0] = '\0';
      requestUpdate();
      return;
    case c::KeyAction::Evaluate:
      if (screen_ == Screen::WindowEdit) {
        applyWindowEdit();
      } else {
        evaluateInput();
      }
      return;
    case c::KeyAction::OpenGraph:
      if (screen_ == Screen::WindowEdit) return;
      openGraph();
      return;
    case c::KeyAction::OpenHistory:
      if (screen_ == Screen::WindowEdit) return;
      historyScroll_ = 0;
      screen_ = Screen::History;
      requestUpdate();
      return;
    case c::KeyAction::OpenVars:
      if (screen_ == Screen::WindowEdit) return;
      varsScroll_ = 0;
      screen_ = Screen::Vars;
      requestUpdate();
      return;
    case c::KeyAction::OpenFuncs:
      if (screen_ == Screen::WindowEdit) return;
      funcsScroll_ = 0;
      screen_ = Screen::Funcs;
      requestUpdate();
      return;
    case c::KeyAction::OpenHelp:
      if (screen_ == Screen::WindowEdit) return;
      helpPage_ = key.value < kHelpPageCount ? key.value : 0;
      screen_ = Screen::Help;
      requestUpdate();
      return;
    case c::KeyAction::Back:
      if (screen_ == Screen::WindowEdit) {
        cancelWindowEdit();
        return;
      }
      saveNow();
      cp_request_exit(0);
      return;
    case c::KeyAction::SetAngle:
      context_.angleMode = static_cast<c::AngleMode>(key.value);
      config_.angleMode = context_.angleMode;
      c::saveConfig(config_);
      requestUpdate();
      return;
    case c::KeyAction::CycleAngle:
      context_.angleMode = static_cast<c::AngleMode>((static_cast<int>(context_.angleMode) + 1) % 3);
      config_.angleMode = context_.angleMode;
      c::saveConfig(config_);
      requestUpdate();
      return;
    case c::KeyAction::SetNumberFormat:
      context_.format.mode = static_cast<c::NumberFormatMode>(key.value);
      config_.format = context_.format;
      requestUpdate();
      return;
    case c::KeyAction::SetNumberBase:
      context_.format.base = static_cast<c::NumberBase>(key.value);
      config_.format = context_.format;
      requestUpdate();
      return;
    case c::KeyAction::StepDigits:
      if (key.value == 1) {
        if (context_.format.significantDigits < 17) ++context_.format.significantDigits;
      } else {
        if (context_.format.significantDigits > 1) --context_.format.significantDigits;
      }
      config_.format = context_.format;
      requestUpdate();
      return;
    case c::KeyAction::ToggleComplex:
      context_.format.complexPolar = !context_.format.complexPolar;
      config_.format = context_.format;
      requestUpdate();
      return;
    case c::KeyAction::ToggleBitWidth:
      context_.format.bitWidth = context_.format.bitWidth == 64 ? 32 : 64;
      config_.format = context_.format;
      requestUpdate();
      return;
  }
}

bool CalculatorApp::handleBack() {
  if (screen_ == Screen::Main) {
    saveNow();
    cp_request_exit(0);
    return true;
  }
  if (screen_ == Screen::WindowEdit) {
    cancelWindowEdit();
    return true;
  }
  if (screen_ == Screen::Table || screen_ == Screen::GraphSettings) {
    screen_ = Screen::Graph;
    requestUpdate();
    return true;
  }
  screen_ = Screen::Main;
  requestUpdate();
  return true;
}

void CalculatorApp::handleMainTap(const int x, const int y) {
  const int tab = c::tabAt(layout_, x, y);
  if (tab >= 0) {
    page_ = static_cast<c::CalcPage>(tab);
    innerIndex_ = 0;
    requestUpdate();
    return;
  }
  const int innerCount = c::innerTabCount(page_);
  if (innerCount > 1) {
    const int inner = c::innerTabAt(layout_, innerCount, x, y);
    if (inner >= 0) {
      innerIndex_ = static_cast<uint8_t>(inner);
      requestUpdate();
      return;
    }
  }
  const int arrow = c::arrowAt(layout_, x, y);
  if (arrow >= 0) {
    moveCursorByArrow(arrow);
    requestUpdate();
    return;
  }
  const int keyIndex = c::keyAt(layout_, page_, innerIndex_, x, y);
  if (keyIndex >= 0) {
    activateKey(c::keyGroup(page_, innerIndex_).keys[keyIndex]);
    return;
  }
  if (x >= layout_.editorBox.x && x < layout_.editorBox.x + layout_.editorBox.w && y >= layout_.editorBox.y &&
      y < layout_.editorBox.y + layout_.editorBox.h) {
    placeCursorAt(x, y);
    requestUpdate();
  }
}

calc::CalcRect CalculatorApp::historyRowRect(const int visibleRow) const {
  return c::CalcRect{10, static_cast<int16_t>(64 + visibleRow * 110), static_cast<int16_t>(layout_.width - 20), 104};
}

calc::CalcRect CalculatorApp::varsRowRect(const int visibleRow) const {
  return c::CalcRect{10, static_cast<int16_t>(64 + visibleRow * 64), static_cast<int16_t>(layout_.width - 20), 56};
}

calc::CalcRect CalculatorApp::funcsRowRect(const int visibleRow) const {
  return c::CalcRect{10, static_cast<int16_t>(64 + visibleRow * 64), static_cast<int16_t>(layout_.width - 20), 56};
}

calc::CalcRect CalculatorApp::tableRowRect(const int visibleRow) const {
  return c::CalcRect{10, static_cast<int16_t>(64 + visibleRow * 44), static_cast<int16_t>(layout_.width - 20), 40};
}

void CalculatorApp::openGraph() {
  if (editor_.length() > 0) {
    copyBoundedUtf8(graphExpr_, sizeof(graphExpr_), editor_.text());
  }
  if (graphExpr_[0] == '\0') {
    std::snprintf(resultLine_, sizeof(resultLine_), "NO EXPRESSION");
    requestUpdate();
    return;
  }
  c::GraphExprSpan spans[c::kMaxGraphCurves];
  const int count =
      c::splitGraphExpressions(graphExpr_, static_cast<int>(std::strlen(graphExpr_)), spans, c::kMaxGraphCurves);
  if (count == 0) {
    std::snprintf(resultLine_, sizeof(resultLine_), "NO EXPRESSION");
    requestUpdate();
    return;
  }
  for (int i = 0; i < count; ++i) {
    const char* segment = graphExpr_ + spans[i].start;
    c::GraphPlotInfo info;
    c::CalcError classifyError = c::CalcError::None;
    if (!c::classifyGraphExpression(segment, spans[i].length, info, classifyError)) {
      showError(classifyError);
      requestUpdate();
      return;
    }
    c::ParsedStatement statement;
    if (!c::parseStatement(segment + info.exprStart[0], info.exprLength[0], ast_, statement)) {
      showError(statement.error.code);
      requestUpdate();
      return;
    }
    if (statement.kind != c::StatementKind::Expression) {
      showError(c::CalcError::Syntax);
      requestUpdate();
      return;
    }
    for (int sub = 1; sub < info.expressionCount; ++sub) {
      if (!c::parseStatement(segment + info.exprStart[sub], info.exprLength[sub], graphAst2_, statement)) {
        showError(statement.error.code);
        requestUpdate();
        return;
      }
      if (statement.kind != c::StatementKind::Expression) {
        showError(c::CalcError::Syntax);
        requestUpdate();
        return;
      }
    }
  }
  page_ = c::CalcPage::Num;
  innerIndex_ = 0;
  activeCurve_ = 0;
  graphStatus_[0] = '\0';
  screen_ = Screen::Graph;
  requestUpdate();
}

void CalculatorApp::handleGraphInput(const cpapp::InputState& input) {
  if (!input.wasTapped()) return;
  const int x = input.touchX;
  const int y = input.touchY;
  if (c::contains(layout_.graphPlot, x, y)) {
    traceGraphAt(x, y);
    return;
  }
  const int control = c::graphControlAt(layout_, x, y);
  if (control < 0) return;
  if (control == 13) {
    screen_ = Screen::Main;
    requestUpdate();
    return;
  }
  if (control == 12) {
    screen_ = Screen::GraphSettings;
    requestUpdate();
    return;
  }
  if (control == 11) {
    c::GraphExprSpan spans[c::kMaxGraphCurves];
    const int count =
        c::splitGraphExpressions(graphExpr_, static_cast<int>(std::strlen(graphExpr_)), spans, c::kMaxGraphCurves);
    if (count > 0) {
      activeCurve_ = (activeCurve_ + 1) % count;
      std::snprintf(graphStatus_, sizeof(graphStatus_), "ACTIVE CURVE %d/%d", activeCurve_ + 1, count);
      requestUpdate();
    }
    return;
  }
  if (control == 8) {
    openTable();
    return;
  }
  if (control == 9) {
    const c::CalcRect& plot = layout_.graphPlot;
    traceGraphAt(plot.x + plot.w / 2, plot.y + plot.h / 2);
    return;
  }
  if (control == 10) {
    analyzeCurrentGraph();
    return;
  }
  if (control == 6) {
    openWindowEdit();
    return;
  }
  c::GraphWindow window{config_.xmin, config_.xmax, config_.ymin, config_.ymax};
  if (control == 7) {
    window = c::GraphWindow{};
  } else {
    switch (control) {
      case 0:
        c::panWindow(window, -0.1, 0.0);
        break;
      case 1:
        c::panWindow(window, 0.1, 0.0);
        break;
      case 2:
        c::panWindow(window, 0.0, 0.1);
        break;
      case 3:
        c::panWindow(window, 0.0, -0.1);
        break;
      case 4:
        c::zoomWindow(window, 1.25);
        break;
      case 5:
        c::zoomWindow(window, 0.8);
        break;
      default:
        return;
    }
  }
  if (c::windowValid(window)) {
    config_.xmin = window.xmin;
    config_.xmax = window.xmax;
    config_.ymin = window.ymin;
    config_.ymax = window.ymax;
  }
  graphStatus_[0] = '\0';
  requestUpdate();
}

void CalculatorApp::openWindowEdit() {
  copyBoundedUtf8(mainExprBackup_, sizeof(mainExprBackup_), editor_.text());
  copyBoundedUtf8(mainResultBackup_, sizeof(mainResultBackup_), resultLine_);
  char xmin[24];
  char xmax[24];
  char ymin[24];
  char ymax[24];
  c::formatNumber(config_.xmin, xmin, sizeof(xmin), 6);
  c::formatNumber(config_.xmax, xmax, sizeof(xmax), 6);
  c::formatNumber(config_.ymin, ymin, sizeof(ymin), 6);
  c::formatNumber(config_.ymax, ymax, sizeof(ymax), 6);
  char text[128];
  std::snprintf(text, sizeof(text), "%s, %s, %s, %s", xmin, xmax, ymin, ymax);
  editor_.setText(text);
  std::snprintf(resultLine_, sizeof(resultLine_), "XMIN, XMAX, YMIN, YMAX");
  page_ = c::CalcPage::Num;
  innerIndex_ = 0;
  screen_ = Screen::WindowEdit;
  requestUpdate();
}

void CalculatorApp::cancelWindowEdit() {
  editor_.setText(mainExprBackup_);
  copyBoundedUtf8(resultLine_, sizeof(resultLine_), mainResultBackup_);
  screen_ = Screen::Graph;
  requestUpdate();
}

void CalculatorApp::applyWindowEdit() {
  const char* text = editor_.text();
  const int length = editor_.length();
  double values[4] = {};
  int valueCount = 0;
  int start = 0;
  while (start <= length && valueCount < 4) {
    int end = start;
    while (end < length && text[end] != ',') ++end;
    int first = start;
    int last = end;
    while (first < last && (text[first] == ' ' || text[first] == '\t')) ++first;
    while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t')) --last;
    if (last > first) {
      c::ParsedStatement statement;
      if (!c::parseStatement(text + first, last - first, ast_, statement)) {
        showError(statement.error.code);
        requestUpdate();
        return;
      }
      if (statement.kind != c::StatementKind::Expression) {
        showError(c::CalcError::Syntax);
        requestUpdate();
        return;
      }
      double value = 0.0;
      c::ErrorInfo error;
      if (!c::evaluateNode(ast_, statement.root, context_, value, error)) {
        showError(error.code);
        requestUpdate();
        return;
      }
      if (!std::isfinite(value)) {
        showError(c::CalcError::Domain);
        requestUpdate();
        return;
      }
      values[valueCount++] = value;
    }
    if (end >= length) break;
    start = end + 1;
  }
  if (valueCount != 4) {
    showError(c::CalcError::Domain);
    requestUpdate();
    return;
  }
  c::GraphWindow window{values[0], values[1], values[2], values[3]};
  if (!c::windowValid(window)) {
    showError(c::CalcError::Domain);
    requestUpdate();
    return;
  }
  config_.xmin = window.xmin;
  config_.xmax = window.xmax;
  config_.ymin = window.ymin;
  config_.ymax = window.ymax;
  editor_.setText(mainExprBackup_);
  copyBoundedUtf8(resultLine_, sizeof(resultLine_), mainResultBackup_);
  screen_ = Screen::Graph;
  requestUpdate();
}

int CalculatorApp::historyVisibleRows() const { return 5; }

int CalculatorApp::varsVisibleRows() const { return 8; }

int CalculatorApp::tableVisibleRows() const { return 10; }

void CalculatorApp::handleHistoryInput(const cpapp::InputState& input) {
  if (input.swipeDir == CP_SWIPE_UP) {
    const int maxScroll = historyCount_ > historyVisibleRows() ? historyCount_ - historyVisibleRows() : 0;
    if (historyScroll_ < maxScroll) {
      ++historyScroll_;
      requestUpdate();
    }
    return;
  }
  if (input.swipeDir == CP_SWIPE_DOWN) {
    if (historyScroll_ > 0) {
      --historyScroll_;
      requestUpdate();
    }
    return;
  }
  if (!input.wasTapped()) return;
  const int x = input.touchX;
  const int y = input.touchY;
  if (c::contains(layout_.historyClear, x, y)) {
    historyCount_ = 0;
    historyScroll_ = 0;
    historyLoadFailed_ = false;
    c::saveHistory(history_, 0);
    requestUpdate();
    return;
  }
  if (c::contains(layout_.historyBack, x, y)) {
    screen_ = Screen::Main;
    requestUpdate();
    return;
  }
  for (int row = 0; row < historyVisibleRows(); ++row) {
    if (!c::contains(historyRowRect(row), x, y)) continue;
    const int index = historyScroll_ + row;
    if (index < historyCount_) {
      if (editor_.setText(history_[index].expression)) {
        copyBoundedUtf8(resultLine_, sizeof(resultLine_), history_[index].result);
        screen_ = Screen::Main;
        requestUpdate();
      }
    }
    return;
  }
}

void CalculatorApp::handleVarsInput(const cpapp::InputState& input) {
  if (input.swipeDir == CP_SWIPE_UP) {
    const int maxScroll = context_.variableCount > varsVisibleRows() ? context_.variableCount - varsVisibleRows() : 0;
    if (varsScroll_ < maxScroll) {
      ++varsScroll_;
      requestUpdate();
    }
    return;
  }
  if (input.swipeDir == CP_SWIPE_DOWN) {
    if (varsScroll_ > 0) {
      --varsScroll_;
      requestUpdate();
    }
    return;
  }
  if (!input.wasTapped()) return;
  const int x = input.touchX;
  const int y = input.touchY;
  if (c::contains(layout_.historyBack, x, y)) {
    screen_ = Screen::Main;
    requestUpdate();
    return;
  }
  if (c::contains(layout_.historyClear, x, y)) {
    context_.clearVariables();
    varsScroll_ = 0;
    resultLine_[0] = '\0';
    requestUpdate();
    return;
  }
  for (int row = 0; row < varsVisibleRows(); ++row) {
    const c::CalcRect rowRect = varsRowRect(row);
    if (!c::contains(rowRect, x, y)) continue;
    const int index = varsScroll_ + row;
    if (index < context_.variableCount) {
      const c::CalcRect deleteRect{static_cast<int16_t>(rowRect.x + rowRect.w - 64), rowRect.y, 64, rowRect.h};
      if (c::contains(deleteRect, x, y)) {
        for (int i = index; i + 1 < context_.variableCount; ++i) {
          context_.variables[i] = context_.variables[i + 1];
        }
        --context_.variableCount;
        context_.variables[context_.variableCount] = c::Variable{};
        const int maxScroll =
            context_.variableCount > varsVisibleRows() ? context_.variableCount - varsVisibleRows() : 0;
        if (varsScroll_ > maxScroll) varsScroll_ = maxScroll;
        requestUpdate();
        return;
      }
      char name[40];
      if (context_.variables[index].name[0] != '\0') {
        std::snprintf(name, sizeof(name), "%s", context_.variables[index].name);
      } else {
        const int bytes = c::utf8EncodeCodepoint(context_.variables[index].symbol, name);
        name[bytes] = '\0';
      }
      if (!editor_.insert(name)) {
        showError(c::CalcError::TooComplex);
      }
      screen_ = Screen::Main;
      requestUpdate();
    }
    return;
  }
}

void CalculatorApp::handleFuncsInput(const cpapp::InputState& input) {
  if (input.swipeDir == CP_SWIPE_UP) {
    const int maxScroll = context_.functionCount > varsVisibleRows() ? context_.functionCount - varsVisibleRows() : 0;
    if (funcsScroll_ < maxScroll) {
      ++funcsScroll_;
      requestUpdate();
    }
    return;
  }
  if (input.swipeDir == CP_SWIPE_DOWN) {
    if (funcsScroll_ > 0) {
      --funcsScroll_;
      requestUpdate();
    }
    return;
  }
  if (!input.wasTapped()) return;
  const int x = input.touchX;
  const int y = input.touchY;
  if (c::contains(layout_.historyBack, x, y)) {
    screen_ = Screen::Main;
    requestUpdate();
    return;
  }
  if (c::contains(layout_.historyClear, x, y)) {
    context_.functionCount = 0;
    funcsScroll_ = 0;
    requestUpdate();
    return;
  }
  for (int row = 0; row < varsVisibleRows(); ++row) {
    const c::CalcRect rowRect = funcsRowRect(row);
    if (!c::contains(rowRect, x, y)) continue;
    const int index = funcsScroll_ + row;
    if (index < context_.functionCount && context_.functions[index].used) {
      const c::CalcRect deleteRect{static_cast<int16_t>(rowRect.x + rowRect.w - 64), rowRect.y, 64, rowRect.h};
      if (c::contains(deleteRect, x, y)) {
        for (int i = index; i + 1 < context_.functionCount; ++i) {
          context_.functions[i] = context_.functions[i + 1];
        }
        --context_.functionCount;
        context_.functions[context_.functionCount] = c::UserFunction{};
        const int maxScroll =
            context_.functionCount > varsVisibleRows() ? context_.functionCount - varsVisibleRows() : 0;
        if (funcsScroll_ > maxScroll) funcsScroll_ = maxScroll;
        requestUpdate();
        return;
      }
      char token[40];
      std::snprintf(token, sizeof(token), "%s(", context_.functions[index].name);
      if (!editor_.insert(token)) showError(c::CalcError::TooComplex);
      screen_ = Screen::Main;
      requestUpdate();
    }
    return;
  }
}

void CalculatorApp::openTable() {
  tableScroll_ = 0;
  screen_ = Screen::Table;
  requestUpdate();
}

void CalculatorApp::traceGraphAt(const int x, const int y) {
  c::GraphExprSpan spans[c::kMaxGraphCurves];
  const int count =
      c::splitGraphExpressions(graphExpr_, static_cast<int>(std::strlen(graphExpr_)), spans, c::kMaxGraphCurves);
  if (count <= 0) return;
  if (activeCurve_ >= count) activeCurve_ = 0;
  const char* segment = graphExpr_ + spans[activeCurve_].start;
  c::GraphPlotInfo info;
  c::CalcError classifyError = c::CalcError::None;
  if (!c::classifyGraphExpression(segment, spans[activeCurve_].length, info, classifyError)) {
    return;
  }
  const c::CalcRect& plot = layout_.graphPlot;
  const int ix = plot.x + 2;
  const int iy = plot.y + 2;
  const int iw = plot.w - 4;
  const int ih = plot.h - 4;
  const c::GraphWindow window{config_.xmin, config_.xmax, config_.ymin, config_.ymax};
  if (!c::windowValid(window) || iw <= 2 || ih <= 2) return;
  const double xValue =
      window.xmin + (window.xmax - window.xmin) * static_cast<double>(x - ix) / static_cast<double>(iw - 1);
  const double yValue =
      window.ymax - (window.ymax - window.ymin) * static_cast<double>(y - iy) / static_cast<double>(ih - 1);
  c::ParsedStatement statement;
  if (!c::parseStatement(segment + info.exprStart[0], info.exprLength[0], ast_, statement) ||
      statement.kind != c::StatementKind::Expression) {
    std::snprintf(graphStatus_, sizeof(graphStatus_), "TRACE: SYNTAX");
    requestUpdate();
    return;
  }
  double result = 0.0;
  c::GraphEvalStatus status = c::GraphEvalStatus::Ok;
  c::ErrorInfo error;
  if (info.kind == c::GraphPlotKind::FunctionY) {
    if (!c::evaluateGraphExpression(ast_, statement.root, context_, static_cast<uint32_t>('x'), xValue, result, status,
                                    error)) {
      std::snprintf(graphStatus_, sizeof(graphStatus_), "TRACE: UNDEFINED");
      requestUpdate();
      return;
    }
    char xs[24];
    char ys[24];
    c::formatNumber(xValue, xs, sizeof(xs), context_.format);
    c::formatNumber(result, ys, sizeof(ys), context_.format);
    std::snprintf(graphStatus_, sizeof(graphStatus_), "TRACE  x=%s  y=%s", xs, ys);
  } else if (info.kind == c::GraphPlotKind::FunctionX) {
    if (!c::evaluateGraphExpression(ast_, statement.root, context_, static_cast<uint32_t>('y'), yValue, result, status,
                                    error)) {
      std::snprintf(graphStatus_, sizeof(graphStatus_), "TRACE: UNDEFINED");
      requestUpdate();
      return;
    }
    char xs[24];
    char ys[24];
    c::formatNumber(result, xs, sizeof(xs), context_.format);
    c::formatNumber(yValue, ys, sizeof(ys), context_.format);
    std::snprintf(graphStatus_, sizeof(graphStatus_), "TRACE  x=%s  y=%s", xs, ys);
  } else if (info.kind == c::GraphPlotKind::Sequence) {
    char variable[32];
    double start = 1.0;
    double end = 1.0;
    if (!readSequenceSetup(info, segment, graphAst2_, context_, variable, sizeof(variable), start, end)) {
      std::snprintf(graphStatus_, sizeof(graphStatus_), "TRACE: INVALID SEQUENCE");
      requestUpdate();
      return;
    }
    const double n = std::floor(xValue + 0.5);
    if (n < start || n > end) {
      std::snprintf(graphStatus_, sizeof(graphStatus_), "TRACE: OUTSIDE SEQUENCE");
      requestUpdate();
      return;
    }
    if (!c::evaluateGraphExpressionNamed(ast_, statement.root, context_, variable,
                                         static_cast<int>(std::strlen(variable)), n, result, status, error)) {
      std::snprintf(graphStatus_, sizeof(graphStatus_), "TRACE: UNDEFINED");
      requestUpdate();
      return;
    }
    char ns[24];
    char ys[24];
    c::formatNumber(n, ns, sizeof(ns), context_.format);
    c::formatNumber(result, ys, sizeof(ys), context_.format);
    std::snprintf(graphStatus_, sizeof(graphStatus_), "TRACE  n=%s  a(n)=%s", ns, ys);
  } else {
    std::snprintf(graphStatus_, sizeof(graphStatus_), "TRACE: NOT AVAILABLE FOR THIS PLOT");
  }
  requestUpdate();
}

void CalculatorApp::analyzeCurrentGraph() {
  c::GraphExprSpan spans[c::kMaxGraphCurves];
  const int count =
      c::splitGraphExpressions(graphExpr_, static_cast<int>(std::strlen(graphExpr_)), spans, c::kMaxGraphCurves);
  if (count <= 0) return;
  if (activeCurve_ >= count) activeCurve_ = 0;
  const char* segment = graphExpr_ + spans[activeCurve_].start;
  c::GraphPlotInfo info;
  c::CalcError classifyError = c::CalcError::None;
  if (!c::classifyGraphExpression(segment, spans[activeCurve_].length, info, classifyError) ||
      info.kind != c::GraphPlotKind::FunctionY) {
    std::snprintf(graphStatus_, sizeof(graphStatus_), "ANALYZE: CURVE Y=F(X) ONLY");
    requestUpdate();
    return;
  }
  c::ParsedStatement statement;
  if (!c::parseStatement(segment + info.exprStart[0], info.exprLength[0], ast_, statement) ||
      statement.kind != c::StatementKind::Expression) {
    std::snprintf(graphStatus_, sizeof(graphStatus_), "ANALYZE: SYNTAX");
    requestUpdate();
    return;
  }
  const uint8_t activeRoot = statement.root;
  const c::GraphWindow window{config_.xmin, config_.xmax, config_.ymin, config_.ymax};
  c::GraphAnalysisResult analysis;
  c::ErrorInfo error;
  if (!c::analyzeFunctionGraph(ast_, activeRoot, context_, window, analysis, error)) {
    std::snprintf(graphStatus_, sizeof(graphStatus_), "ANALYZE: %s", c::errorText(error.code));
    requestUpdate();
    return;
  }
  int used = std::snprintf(graphStatus_, sizeof(graphStatus_), "ROOTS:");
  for (int i = 0; i < analysis.rootCount && i < 3 && used > 0 && static_cast<size_t>(used) < sizeof(graphStatus_);
       ++i) {
    char root[24];
    c::formatNumber(analysis.roots[i], root, sizeof(root), context_.format);
    const int written = std::snprintf(graphStatus_ + used, sizeof(graphStatus_) - static_cast<size_t>(used), "%s%s",
                                      i == 0 ? " " : ", ", root);
    if (written <= 0 || static_cast<size_t>(written) >= sizeof(graphStatus_) - static_cast<size_t>(used)) break;
    used += written;
  }
  if (analysis.rootCount == 0 && used > 0 && static_cast<size_t>(used) < sizeof(graphStatus_)) {
    const int written = std::snprintf(graphStatus_ + used, sizeof(graphStatus_) - static_cast<size_t>(used), " none");
    if (written > 0) used += written;
  }
  // Intersections with other y=f(x) curves against the active curve.
  for (int other = 0; other < count; ++other) {
    if (other == activeCurve_) continue;
    c::GraphPlotInfo otherInfo;
    c::CalcError otherError = c::CalcError::None;
    if (!c::classifyGraphExpression(graphExpr_ + spans[other].start, spans[other].length, otherInfo, otherError) ||
        otherInfo.kind != c::GraphPlotKind::FunctionY) {
      continue;
    }
    c::ParsedStatement otherStatement;
    if (!c::parseStatement(graphExpr_ + otherInfo.exprStart[0], otherInfo.exprLength[0], graphAst2_, otherStatement) ||
        otherStatement.kind != c::StatementKind::Expression) {
      continue;
    }
    c::GraphIntersectionResult intersections;
    c::ErrorInfo intersectionError;
    if (!c::findFunctionIntersections(ast_, activeRoot, graphAst2_, otherStatement.root, context_, window,
                                      intersections, intersectionError)) {
      continue;
    }
    if (intersections.count > 0 && used > 0 && static_cast<size_t>(used) < sizeof(graphStatus_)) {
      char xs[24];
      c::formatNumber(intersections.x[0], xs, sizeof(xs), context_.format);
      const int written =
          std::snprintf(graphStatus_ + used, sizeof(graphStatus_) - static_cast<size_t>(used), "  X=(%s,%s)", xs, xs);
      if (written > 0 && static_cast<size_t>(written) < sizeof(graphStatus_) - static_cast<size_t>(used)) {
        used += written;
      }
    }
    break;
  }
  if (analysis.hasIntegral && used > 0 && static_cast<size_t>(used) < sizeof(graphStatus_)) {
    char integral[24];
    c::formatNumber(analysis.integral, integral, sizeof(integral), context_.format);
    const int written =
        std::snprintf(graphStatus_ + used, sizeof(graphStatus_) - static_cast<size_t>(used), "  INT=%s", integral);
    if (written > 0 && static_cast<size_t>(written) < sizeof(graphStatus_) - static_cast<size_t>(used)) {
      used += written;
    }
  }
  if (analysis.extremumCount > 0 && used > 0 && static_cast<size_t>(used) < sizeof(graphStatus_)) {
    char extrema[24];
    c::formatNumber(analysis.extremaX[0], extrema, sizeof(extrema), context_.format);
    std::snprintf(graphStatus_ + used, sizeof(graphStatus_) - static_cast<size_t>(used), "  EXT=%s", extrema);
  }
  requestUpdate();
}

void CalculatorApp::handleTableInput(const cpapp::InputState& input) {
  if (input.swipeDir == CP_SWIPE_UP) {
    if (tableScroll_ < 20) {
      ++tableScroll_;
      requestUpdate();
    }
    return;
  }
  if (input.swipeDir == CP_SWIPE_DOWN) {
    if (tableScroll_ > 0) {
      --tableScroll_;
      requestUpdate();
    }
    return;
  }
  if (!input.wasTapped()) return;
  const int x = input.touchX;
  const int y = input.touchY;
  if (c::contains(layout_.historyBack, x, y)) {
    screen_ = Screen::Graph;
    requestUpdate();
    return;
  }
  if (c::contains(layout_.historyClear, x, y)) {
    if (tableScroll_ < 24) tableScroll_ += tableVisibleRows();
    requestUpdate();
    return;
  }
}

void CalculatorApp::handleHelpInput(const cpapp::InputState& input) {
  if (!input.wasTapped()) return;
  if (helpPage_ + 1 < kHelpPageCount) {
    ++helpPage_;
  } else {
    screen_ = Screen::Main;
  }
  requestUpdate();
}

void CalculatorApp::handleInput(const cpapp::InputState& input) {
  if (input.wasReleased(CP_BUTTON_BACK)) {
    handleBack();
    return;
  }
  if (screen_ == Screen::Main || screen_ == Screen::WindowEdit) {
    if (input.wasTapped()) {
      handleMainTap(input.touchX, input.touchY);
      return;
    }

    // Arrow hold repeat: tap release is handled by handleMainTap, while a
    // stationary hold starts repeating after the initial delay.
    if (input.isTouched()) {
      const int x = input.touchX;
      const int y = input.touchY;
      const int arrow = c::arrowAt(layout_, x, y);
      if (arrow < 0) {
        heldArrow_ = 0xFF;
        return;
      }
      const uint32_t now = cpapp::millis();
      if (heldArrow_ != static_cast<uint8_t>(arrow)) {
        heldArrow_ = static_cast<uint8_t>(arrow);
        lastRepeatMs_ = now;
        moveCursorByArrow(arrow);
        requestUpdate();
        cp_input_swallow_touch();
        return;
      }
      if (now - lastRepeatMs_ >= 400) {
        lastRepeatMs_ = now - 320;
        moveCursorByArrow(arrow);
        requestUpdate();
        cp_input_swallow_touch();
      }
      return;
    }
    heldArrow_ = 0xFF;
  } else if (screen_ == Screen::Graph) {
    handleGraphInput(input);
  } else if (screen_ == Screen::GraphSettings) {
    handleGraphSettingsInput(input);
  } else if (screen_ == Screen::History) {
    handleHistoryInput(input);
  } else if (screen_ == Screen::Vars) {
    handleVarsInput(input);
  } else if (screen_ == Screen::Funcs) {
    handleFuncsInput(input);
  } else if (screen_ == Screen::Help) {
    handleHelpInput(input);
  } else if (screen_ == Screen::Table) {
    handleTableInput(input);
  }
}

void CalculatorApp::renderHeader(const char* title, const char* right) {
  canvas_.fillRect(0, 0, layout_.width, layout_.header.h, true);
  canvas_.drawTextCentered(c::kFont10Bold, 16, 0, layout_.header.h, title, false);
  if (right != nullptr && right[0] != '\0') {
    const int width = canvas_.getTextWidth(c::kFont8Bold, right);
    canvas_.drawTextCentered(c::kFont8Bold, layout_.width - 16 - width, 0, layout_.header.h, right, false);
  }
}

void CalculatorApp::renderArrowStrip() {
  for (int i = 0; i < 4; ++i) {
    const c::CalcRect& rect = layout_.arrows[i];
    canvas_.drawRect(rect.x, rect.y, rect.w, rect.h, 2, true);
    drawArrowGlyph(canvas_, rect, i);
  }
}

void CalculatorApp::renderEditor() {
  const c::CalcRect& box = layout_.editorBox;
  canvas_.drawRect(box.x, box.y, box.w, box.h, 2, true);

  const int textX = c::editorTextX(layout_);
  const int rowHeight = c::editorRowHeight();
  for (int row = 0; row < c::kEditorVisibleRows; ++row) {
    const int bufferRow = editor_.viewportRow() + row;
    const int rowTop = c::editorRowTop(layout_, row);
    if (bufferRow < editor_.rowCount()) {
      const int start = editor_.rowStart(bufferRow);
      const int end = editor_.rowEnd(bufferRow);
      const int length = end - start;
      if (length > 0) {
        char line[160];
        const int copyLength =
            length < static_cast<int>(sizeof(line) - 1) ? length : static_cast<int>(sizeof(line) - 1);
        std::memcpy(line, editor_.text() + start, static_cast<size_t>(copyLength));
        line[copyLength] = '\0';
        canvas_.drawTextCentered(c::kFont10, textX, rowTop, rowHeight, line, true);
      }
    }
    if (bufferRow == editor_.cursorRow()) {
      const c::FontMetrics metrics = c::metricsFor(c::kFont10);
      const int advance = metrics.advanceX > 0 ? metrics.advanceX : 13;
      const int cursorX = textX + editor_.cursorCol() * advance;
      canvas_.fillRect(cursorX, rowTop + 14, 3, 32, true);
    }
  }

  if (editor_.rowCount() > c::kEditorVisibleRows) {
    const c::CalcRect track = c::editorScrollTrack(layout_);
    canvas_.drawRect(track.x, track.y, track.w, track.h, 1, true);
    int thumbHeight = track.h * c::kEditorVisibleRows / editor_.rowCount();
    if (thumbHeight < 18) thumbHeight = 18;
    if (thumbHeight > track.h - 2) thumbHeight = track.h - 2;
    const int maxScroll = editor_.rowCount() - c::kEditorVisibleRows;
    const int thumbY = track.y + 1 + (track.h - thumbHeight - 2) * editor_.viewportRow() / maxScroll;
    canvas_.fillRect(track.x + 1, thumbY, track.w - 2, thumbHeight, true);
  }
}

void CalculatorApp::renderResult() {
  const c::CalcRect& box = layout_.result;
  canvas_.drawRect(box.x, box.y, box.w, box.h, 2, true);
  if (resultLine_[0] != '\0') {
    drawLeftInBox(canvas_, box, 8, resultLine_, true, kResultFonts,
                  static_cast<int>(sizeof(kResultFonts) / sizeof(kResultFonts[0])));
  }
}

void CalculatorApp::renderTabs() {
  for (int i = 0; i < kTabCount; ++i) {
    const c::CalcRect& box = layout_.tabs[i];
    const bool active = static_cast<int>(page_) == i;
    if (active) {
      canvas_.fillRect(box.x, box.y, box.w, box.h, true);
    } else {
      canvas_.drawRect(box.x, box.y, box.w, box.h, 2, true);
    }
    drawCenteredInBox(canvas_, box, kTabLabels[i], !active, kKeyFonts,
                      static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
  }
}

void CalculatorApp::renderInnerTabs() {
  const int count = c::innerTabCount(page_);
  if (count <= 1) return;
  const c::KeyTab& tab = c::keyTab(page_);
  for (int i = 0; i < count; ++i) {
    const c::CalcRect box = c::innerTabRect(layout_, count, i);
    const bool active = static_cast<int>(innerIndex_) == i;
    if (active) {
      canvas_.fillRect(box.x, box.y, box.w, box.h, true);
    } else {
      canvas_.drawRect(box.x, box.y, box.w, box.h, 2, true);
    }
    drawCenteredInBox(canvas_, box, tab.groups[i].label, !active, kInnerTabFonts,
                      static_cast<int>(sizeof(kInnerTabFonts) / sizeof(kInnerTabFonts[0])));
  }
}

void CalculatorApp::renderKeypad() {
  const c::KeyGroup& page = c::keyGroup(page_, innerIndex_);
  const int count = c::keyCount(page);
  for (int i = 0; i < count; ++i) {
    const c::CalcRect box = c::keyRect(layout_, page_, innerIndex_, i);
    const c::KeyDef& key = page.keys[i];
    char labelBuf[24];
    const char* label = keyLabel(key, labelBuf, sizeof(labelBuf));
    const bool inverted =
        key.action == c::KeyAction::Evaluate ||
        (key.action == c::KeyAction::SetAngle && key.value == static_cast<uint8_t>(context_.angleMode)) ||
        (key.action == c::KeyAction::SetNumberFormat && key.value == static_cast<uint8_t>(context_.format.mode)) ||
        (key.action == c::KeyAction::SetNumberBase && key.value == static_cast<uint8_t>(context_.format.base)) ||
        (key.action == c::KeyAction::ToggleComplex && context_.format.complexPolar);
    if (inverted) {
      canvas_.fillRect(box.x, box.y, box.w, box.h, true);
    } else {
      canvas_.drawRect(box.x, box.y, box.w, box.h, 2, true);
    }
    drawCenteredInBox(canvas_, box, label, !inverted, kKeyFonts,
                      static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
  }
}

void CalculatorApp::renderMain() {
  if (screen_ == Screen::WindowEdit) {
    renderHeader("WINDOW", "4 VALUES");
  } else {
    char right[24];
    const char* baseLabel = context_.format.base == c::NumberBase::Hex   ? "HEX"
                            : context_.format.base == c::NumberBase::Bin ? "BIN"
                            : context_.format.base == c::NumberBase::Oct ? "OCT"
                                                                         : nullptr;
    if (baseLabel != nullptr) {
      std::snprintf(right, sizeof(right), "%s %s", currentAngleLabel(), baseLabel);
    } else {
      std::snprintf(right, sizeof(right), "%s", currentAngleLabel());
    }
    renderHeader("CALC", right);
  }
  renderArrowStrip();
  renderEditor();
  renderResult();
  renderTabs();
  renderInnerTabs();
  renderKeypad();
}

void CalculatorApp::renderGraph() {
  c::GraphExprSpan spans[c::kMaxGraphCurves];
  const int expressionCount =
      c::splitGraphExpressions(graphExpr_, static_cast<int>(std::strlen(graphExpr_)), spans, c::kMaxGraphCurves);
  char right[24];
  if (expressionCount == 0) {
    std::snprintf(right, sizeof(right), "NO EXPR");
  } else {
    std::snprintf(right, sizeof(right), "%d CURVE%s", expressionCount, expressionCount == 1 ? "" : "S");
  }
  renderHeader("GRAPH", right);

  const c::CalcRect& plot = layout_.graphPlot;
  canvas_.drawRect(plot.x, plot.y, plot.w, plot.h, 2, true);
  const int ix = plot.x + 2;
  const int iy = plot.y + 2;
  const int iw = plot.w - 4;
  const int ih = plot.h - 4;
  const c::GraphWindow window{config_.xmin, config_.xmax, config_.ymin, config_.ymax};
  if (!c::windowValid(window) || iw <= 2 || ih <= 2) return;
  const double xSpan = window.xmax - window.xmin;
  const double ySpan = window.ymax - window.ymin;
  const double xStep = c::niceGridStep(xSpan);
  const double yStep = c::niceGridStep(ySpan);
  const auto toPxX = [&](const double x) {
    return static_cast<double>(ix) + ((x - window.xmin) / xSpan) * static_cast<double>(iw - 1);
  };
  const auto toPxY = [&](const double y) {
    return static_cast<double>(iy + ih - 1) - ((y - window.ymin) / ySpan) * static_cast<double>(ih - 1);
  };
  const auto drawClipped = [&](const double x0, const double y0, const double x1, const double y1, const bool thick) {
    double ox0 = 0.0;
    double oy0 = 0.0;
    double ox1 = 0.0;
    double oy1 = 0.0;
    if (!c::clipSegment(x0, y0, x1, y1, ix, ix + iw - 1, iy, iy + ih - 1, ox0, oy0, ox1, oy1)) return;
    canvas_.drawLine(static_cast<int>(std::lround(ox0)), static_cast<int>(std::lround(oy0)),
                     static_cast<int>(std::lround(ox1)), static_cast<int>(std::lround(oy1)), thick ? 3 : 2, true);
  };

  // Dotted grid.
  int guard = 0;
  if (config_.graphGrid) {
    for (double value = std::ceil(window.xmin / xStep) * xStep; value <= window.xmax + xStep * 1e-6 && guard < 64;
         value += xStep, ++guard) {
      if (std::fabs(value) < xStep * 1e-6) continue;
      const double px = toPxX(value);
      drawDottedLine(canvas_, px, iy, px, iy + ih - 1);
    }
    guard = 0;
    for (double value = std::ceil(window.ymin / yStep) * yStep; value <= window.ymax + yStep * 1e-6 && guard < 64;
         value += yStep, ++guard) {
      if (std::fabs(value) < yStep * 1e-6) continue;
      const double py = toPxY(value);
      drawDottedLine(canvas_, ix, py, ix + iw - 1, py);
    }
  }

  const bool xAxisVisible = window.ymin <= 0.0 && window.ymax >= 0.0;
  const bool yAxisVisible = window.xmin <= 0.0 && window.xmax >= 0.0;
  const int xAxisY = xAxisVisible ? static_cast<int>(std::lround(toPxY(0.0))) : -1;
  const int yAxisX = yAxisVisible ? static_cast<int>(std::lround(toPxX(0.0))) : -1;
  if (xAxisVisible) canvas_.drawLine(ix, xAxisY, ix + iw - 1, xAxisY, 2, true);
  if (yAxisVisible) canvas_.drawLine(yAxisX, iy, yAxisX, iy + ih - 1, 2, true);

  // Tick labels.
  guard = 0;
  for (double value = std::ceil(window.xmin / xStep) * xStep; value <= window.xmax + xStep * 1e-6 && guard < 64;
       value += xStep, ++guard) {
    if (std::fabs(value) < xStep * 1e-6) continue;
    char label[24];
    c::formatNumber(value, label, sizeof(label), 3);
    const int px = static_cast<int>(std::lround(toPxX(value)));
    const int width = canvas_.getTextWidth(c::kFont6, label);
    int labelX = px - width / 2;
    if (labelX < ix) labelX = ix;
    if (labelX + width > ix + iw) labelX = ix + iw - width;
    const int labelY = xAxisVisible && xAxisY + 18 < iy + ih ? xAxisY + 2 : iy + ih - 18;
    canvas_.drawTextCentered(c::kFont6, labelX, labelY, 16, label, true);
  }
  guard = 0;
  for (double value = std::ceil(window.ymin / yStep) * yStep; value <= window.ymax + yStep * 1e-6 && guard < 64;
       value += yStep, ++guard) {
    if (std::fabs(value) < yStep * 1e-6) continue;
    char label[24];
    c::formatNumber(value, label, sizeof(label), 3);
    const int py = static_cast<int>(std::lround(toPxY(value)));
    const int width = canvas_.getTextWidth(c::kFont6, label);
    int labelX = yAxisVisible ? yAxisX - width - 4 : ix + 4;
    if (labelX < ix) labelX = ix;
    canvas_.drawTextCentered(c::kFont6, labelX, py - 8, 16, label, true);
  }

  bool curveExplicit[c::kMaxGraphCurves] = {};
  for (int curveIndex = 0; curveIndex < expressionCount; ++curveIndex) {
    const char* segment = graphExpr_ + spans[curveIndex].start;
    c::GraphPlotInfo info;
    c::CalcError classifyError = c::CalcError::None;
    if (!c::classifyGraphExpression(segment, spans[curveIndex].length, info, classifyError)) {
      continue;
    }
    const bool thick = curveIndex == 0;
    const bool dashed = curveIndex > 0;
    c::ParsedStatement statement;
    if (!c::parseStatement(segment + info.exprStart[0], info.exprLength[0], ast_, statement) ||
        statement.kind != c::StatementKind::Expression) {
      continue;
    }
    curveExplicit[curveIndex] = true;
    if (info.kind == c::GraphPlotKind::FunctionY || info.kind == c::GraphPlotKind::FunctionX) {
      const bool yOfX = info.kind == c::GraphPlotKind::FunctionY;
      const uint32_t variableSymbol = static_cast<uint32_t>(yOfX ? 'x' : 'y');
      const int sampleCount = yOfX ? iw : ih;
      bool prevValid = false;
      double prevPx = 0.0;
      double prevPy = 0.0;
      for (int sample = 0; sample < sampleCount; ++sample) {
        const double t = static_cast<double>(sample) / static_cast<double>(sampleCount - 1);
        const double variableValue = yOfX ? window.xmin + xSpan * t : window.ymax - ySpan * t;
        double evaluated = 0.0;
        c::ErrorInfo error;
        c::GraphEvalStatus status = c::GraphEvalStatus::Ok;
        if (!c::evaluateGraphExpression(ast_, statement.root, context_, variableSymbol, variableValue, evaluated,
                                        status, error)) {
          prevValid = false;
          continue;
        }
        const double px = yOfX ? static_cast<double>(ix + sample) : toPxX(evaluated);
        const double py = yOfX ? toPxY(evaluated) : static_cast<double>(iy + sample);
        if (prevValid && (!dashed || ((sample / 6) % 2) == 0)) drawClipped(prevPx, prevPy, px, py, thick);
        prevValid = true;
        prevPx = px;
        prevPy = py;
      }
      continue;
    }
    if (info.kind == c::GraphPlotKind::Parametric || info.kind == c::GraphPlotKind::Polar) {
      c::ParsedStatement secondStatement;
      if (info.kind == c::GraphPlotKind::Parametric &&
          (!c::parseStatement(segment + info.exprStart[1], info.exprLength[1], graphAst2_, secondStatement) ||
           secondStatement.kind != c::StatementKind::Expression)) {
        continue;
      }
      const bool polar = info.kind == c::GraphPlotKind::Polar;
      const int samples = polar ? 240 : 160;
      bool prevValid = false;
      double prevPx = 0.0;
      double prevPy = 0.0;
      for (int sample = 0; sample <= samples; ++sample) {
        const double t = 6.283185307179586 * static_cast<double>(sample) / static_cast<double>(samples);
        double pxValue = 0.0;
        double pyValue = 0.0;
        c::ErrorInfo error;
        c::GraphEvalStatus status = c::GraphEvalStatus::Ok;
        bool ok = false;
        if (polar) {
          double radius = 0.0;
          ok = c::evaluateGraphExpressionNamed(ast_, statement.root, context_, "theta", 5, t, radius, status, error);
          pxValue = radius * std::cos(t);
          pyValue = radius * std::sin(t);
        } else {
          double xValue = 0.0;
          double yValue = 0.0;
          ok = c::evaluateGraphExpressionNamed(ast_, statement.root, context_, "t", 1, t, xValue, status, error) &&
               c::evaluateGraphExpressionNamed(graphAst2_, secondStatement.root, context_, "t", 1, t, yValue, status,
                                               error);
          pxValue = xValue;
          pyValue = yValue;
        }
        if (!ok || !std::isfinite(pxValue) || !std::isfinite(pyValue)) {
          prevValid = false;
          continue;
        }
        const double px = toPxX(pxValue);
        const double py = toPxY(pyValue);
        if (prevValid && (!dashed || ((sample / 6) % 2) == 0)) drawClipped(prevPx, prevPy, px, py, thick);
        prevValid = true;
        prevPx = px;
        prevPy = py;
      }
      continue;
    }
    if (info.kind == c::GraphPlotKind::Sequence) {
      char variable[32];
      double start = 1.0;
      double end = 1.0;
      if (!readSequenceSetup(info, segment, graphAst2_, context_, variable, sizeof(variable), start, end)) {
        continue;
      }
      const int64_t first = static_cast<int64_t>(std::llround(start));
      const int64_t last = static_cast<int64_t>(std::llround(end));
      if (last < first || last - first > 512) continue;
      for (int64_t n = first; n <= last; ++n) {
        double value = 0.0;
        c::GraphEvalStatus status = c::GraphEvalStatus::Ok;
        c::ErrorInfo error;
        if (!c::evaluateGraphExpressionNamed(ast_, statement.root, context_, variable,
                                             static_cast<int>(std::strlen(variable)), static_cast<double>(n), value,
                                             status, error)) {
          continue;
        }
        const double px = toPxX(static_cast<double>(n));
        const double py = toPxY(value);
        if (px < ix || px > ix + iw - 1 || py < iy || py > iy + ih - 1) continue;
        canvas_.fillRect(static_cast<int>(std::lround(px)) - 2, static_cast<int>(std::lround(py)) - 2, 4, 4, true);
      }
      continue;
    }
    // Implicit equation / inequality.
    c::ParsedStatement secondStatement;
    if (!c::parseStatement(segment + info.exprStart[1], info.exprLength[1], graphAst2_, secondStatement) ||
        secondStatement.kind != c::StatementKind::Expression) {
      continue;
    }
    const int grid = info.kind == c::GraphPlotKind::Implicit ? 28 : 32;
    const double dx = (window.xmax - window.xmin) / static_cast<double>(grid);
    const double dy = (window.ymax - window.ymin) / static_cast<double>(grid);
    for (int row = 0; row < grid; ++row) {
      const double y0 = window.ymin + dy * static_cast<double>(row);
      const double y1 = y0 + dy;
      for (int col = 0; col < grid; ++col) {
        const double x0 = window.xmin + dx * static_cast<double>(col);
        const double x1 = x0 + dx;
        if (info.kind == c::GraphPlotKind::Inequality) {
          double difference = 0.0;
          bool defined = false;
          c::ErrorInfo error;
          if (!c::evaluateGraphRelation(ast_, statement.root, secondStatement.root, context_,
                                        static_cast<uint32_t>('x'), 0.5 * (x0 + x1), static_cast<uint32_t>('y'),
                                        0.5 * (y0 + y1), difference, defined, error) ||
              !defined) {
            continue;
          }
          const c::RelationOp op = static_cast<c::RelationOp>(info.relationOp);
          bool satisfied = false;
          switch (op) {
            case c::RelationOp::Less:
              satisfied = difference < 0.0;
              break;
            case c::RelationOp::LessEqual:
              satisfied = difference <= 0.0;
              break;
            case c::RelationOp::Greater:
              satisfied = difference > 0.0;
              break;
            case c::RelationOp::GreaterEqual:
              satisfied = difference >= 0.0;
              break;
            case c::RelationOp::NotEqual:
              satisfied = std::fabs(difference) > 1e-9;
              break;
            default:
              satisfied = std::fabs(difference) <= 1e-9;
              break;
          }
          if (satisfied) {
            canvas_.fillRect(static_cast<int>(std::lround(toPxX(0.5 * (x0 + x1)))) - 1,
                             static_cast<int>(std::lround(toPxY(0.5 * (y0 + y1)))) - 1, 3, 3, true);
          }
          continue;
        }
        double v00 = 0.0;
        double v10 = 0.0;
        double v01 = 0.0;
        double v11 = 0.0;
        bool d00 = false;
        bool d10 = false;
        bool d01 = false;
        bool d11 = false;
        c::ErrorInfo error;
        if (!c::evaluateGraphRelation(ast_, statement.root, secondStatement.root, context_, static_cast<uint32_t>('x'),
                                      x0, static_cast<uint32_t>('y'), y0, v00, d00, error) ||
            !c::evaluateGraphRelation(ast_, statement.root, secondStatement.root, context_, static_cast<uint32_t>('x'),
                                      x1, static_cast<uint32_t>('y'), y0, v10, d10, error) ||
            !c::evaluateGraphRelation(ast_, statement.root, secondStatement.root, context_, static_cast<uint32_t>('x'),
                                      x0, static_cast<uint32_t>('y'), y1, v01, d01, error) ||
            !c::evaluateGraphRelation(ast_, statement.root, secondStatement.root, context_, static_cast<uint32_t>('x'),
                                      x1, static_cast<uint32_t>('y'), y1, v11, d11, error) ||
            !d00 || !d10 || !d01 || !d11) {
          continue;
        }
        struct Point {
          double x;
          double y;
        } points[4] = {};
        int pointCount = 0;
        const auto addCrossing = [&](const double ax, const double ay, const double av, const double bx,
                                     const double by, const double bv) {
          if ((av < 0.0) == (bv < 0.0)) return;
          const double denominator = av - bv;
          const double t = std::fabs(denominator) > 1e-15 ? av / denominator : 0.5;
          if (pointCount < 4) points[pointCount++] = Point{ax + (bx - ax) * t, ay + (by - ay) * t};
        };
        addCrossing(x0, y0, v00, x1, y0, v10);
        addCrossing(x1, y0, v10, x1, y1, v11);
        addCrossing(x1, y1, v11, x0, y1, v01);
        addCrossing(x0, y1, v01, x0, y0, v00);
        if (pointCount == 2) {
          drawClipped(toPxX(points[0].x), toPxY(points[0].y), toPxX(points[1].x), toPxY(points[1].y), thick);
        } else if (pointCount == 4) {
          drawClipped(toPxX(points[0].x), toPxY(points[0].y), toPxX(points[1].x), toPxY(points[1].y), thick);
          drawClipped(toPxX(points[2].x), toPxY(points[2].y), toPxX(points[3].x), toPxY(points[3].y), thick);
        }
      }
    }
  }

  // Legend.
  if (expressionCount > 0) {
    const int legendHeight = 10 + expressionCount * 20;
    const c::CalcRect legend{static_cast<int16_t>(plot.x + 8), static_cast<int16_t>(plot.y + 8), 224,
                             static_cast<int16_t>(legendHeight)};
    canvas_.fillRect(legend.x, legend.y, legend.w, legend.h, false);
    canvas_.drawRect(legend.x, legend.y, legend.w, legend.h, 2, true);
    for (int i = 0; i < expressionCount; ++i) {
      char line[80];
      char expr[72];
      copySpanBounded(expr, sizeof(expr), graphExpr_, spans[i].start, spans[i].length);
      std::snprintf(line, sizeof(line), "%s%s%s", i == activeCurve_ ? "> " : "  ",
                    curveExplicit[i] ? "" : "y = ", expr);
      const c::CalcRect lineRect{static_cast<int16_t>(legend.x + 6), static_cast<int16_t>(legend.y + 5 + i * 20),
                                 static_cast<int16_t>(legend.w - 12), 18};
      drawLeftInBox(canvas_, lineRect, 0, line, true, kHistoryTextFonts,
                    static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));
    }
  }

  // Status strip.
  canvas_.drawRect(layout_.graphStatus.x, layout_.graphStatus.y, layout_.graphStatus.w, layout_.graphStatus.h, 2, true);
  drawLeftInBox(canvas_, layout_.graphStatus, 8, graphStatus_[0] != '\0' ? graphStatus_ : "TAP PLOT TO TRACE", true,
                kHistoryTextFonts, static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));

  char windowLine[96];
  formatWindowLine(config_, windowLine, sizeof(windowLine));
  canvas_.drawRect(layout_.graphWindow.x, layout_.graphWindow.y, layout_.graphWindow.w, layout_.graphWindow.h, 2, true);
  drawLeftInBox(canvas_, layout_.graphWindow, 8, windowLine, true, kResultFonts,
                static_cast<int>(sizeof(kResultFonts) / sizeof(kResultFonts[0])));

  static constexpr const char* kControlLabels[16] = {nullptr,    nullptr, nullptr, nullptr, "ZOOM -",  "ZOOM +",
                                                     "WINDOW",   "FIT",   "TABLE", "TRACE", "ANALYZE", "CURVE",
                                                     "SETTINGS", "BACK",  nullptr, nullptr};
  static constexpr int kArrowDirections[4] = {2, 3, 0, 1};
  for (int i = 0; i < 16; ++i) {
    if (i >= 4 && kControlLabels[i] == nullptr) continue;
    const c::CalcRect box = c::graphControlRect(layout_, i);
    canvas_.drawRect(box.x, box.y, box.w, box.h, 2, true);
    if (i < 4) {
      drawArrowGlyph(canvas_, box, kArrowDirections[i]);
    } else {
      drawCenteredInBox(canvas_, box, kControlLabels[i], true, kKeyFonts,
                        static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
    }
  }
}

void CalculatorApp::renderHistory() {
  char right[24];
  std::snprintf(right, sizeof(right), "%d ITEMS", historyCount_);
  renderHeader("HISTORY", right);

  for (int row = 0; row < historyVisibleRows(); ++row) {
    const int index = historyScroll_ + row;
    if (index >= historyCount_) continue;
    const c::CalcRect box = historyRowRect(row);
    canvas_.drawRect(box.x, box.y, box.w, box.h, 2, true);
    c::CalcRect exprBox{box.x, static_cast<int16_t>(box.y + 4), box.w, 42};
    c::CalcRect resultBox{box.x, static_cast<int16_t>(box.y + 46), box.w, 54};
    drawLeftInBox(canvas_, exprBox, 10, history_[index].expression, true, kHistoryTextFonts,
                  static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));
    drawLeftInBox(canvas_, resultBox, 10, history_[index].result, true, kResultFonts,
                  static_cast<int>(sizeof(kResultFonts) / sizeof(kResultFonts[0])));
  }
  if (historyCount_ == 0) {
    const c::CalcRect list = layout_.historyList;
    const char* message =
        history_ == nullptr ? "HISTORY UNAVAILABLE" : (historyLoadFailed_ ? "HISTORY READ ERROR" : "NO HISTORY");
    drawCenteredInBox(canvas_, list, message, true, kResultFonts,
                      static_cast<int>(sizeof(kResultFonts) / sizeof(kResultFonts[0])));
  }

  canvas_.drawRect(layout_.historyClear.x, layout_.historyClear.y, layout_.historyClear.w, layout_.historyClear.h, 2,
                   true);
  drawCenteredInBox(canvas_, layout_.historyClear, "CLEAR", true, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
  canvas_.fillRect(layout_.historyBack.x, layout_.historyBack.y, layout_.historyBack.w, layout_.historyBack.h, true);
  drawCenteredInBox(canvas_, layout_.historyBack, "BACK", false, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
}

void CalculatorApp::renderVars() {
  char right[24];
  std::snprintf(right, sizeof(right), "%d VARS", context_.variableCount);
  renderHeader("VARS", right);

  for (int row = 0; row < varsVisibleRows(); ++row) {
    const int index = varsScroll_ + row;
    if (index >= context_.variableCount) continue;
    const c::CalcRect box = varsRowRect(row);
    canvas_.drawRect(box.x, box.y, box.w, box.h, 2, true);
    const c::CalcRect deleteBox{static_cast<int16_t>(box.x + box.w - 64), box.y, 64, box.h};
    canvas_.drawRect(deleteBox.x, deleteBox.y, deleteBox.w, deleteBox.h, 1, true);
    drawCenteredInBox(canvas_, deleteBox, "DEL", true, kKeyFonts,
                      static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
    const c::CalcRect textBox{box.x, box.y, static_cast<int16_t>(box.w - 64), box.h};
    char name[40];
    if (context_.variables[index].name[0] != '\0') {
      std::snprintf(name, sizeof(name), "%s", context_.variables[index].name);
    } else {
      const int bytes = c::utf8EncodeCodepoint(context_.variables[index].symbol, name);
      name[bytes] = '\0';
    }
    char number[64];
    if (c::formatValue(context_.variables[index].value, &context_.workspace, number, sizeof(number), context_.format) <=
        0) {
      std::snprintf(number, sizeof(number), "?");
    }
    char line[160];
    std::snprintf(line, sizeof(line), "%s = %s", name, number);
    drawLeftInBox(canvas_, textBox, 10, line, true, kHistoryTextFonts,
                  static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));
  }
  if (context_.variableCount == 0) {
    const c::CalcRect box{10, 64, static_cast<int16_t>(layout_.width - 20), 120};
    drawCenteredInBox(canvas_, box, "NO VARIABLES", true, kResultFonts,
                      static_cast<int>(sizeof(kResultFonts) / sizeof(kResultFonts[0])));
  }
  canvas_.drawRect(layout_.historyClear.x, layout_.historyClear.y, layout_.historyClear.w, layout_.historyClear.h, 2,
                   true);
  drawCenteredInBox(canvas_, layout_.historyClear, "CLEAR", true, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
  canvas_.fillRect(layout_.historyBack.x, layout_.historyBack.y, layout_.historyBack.w, layout_.historyBack.h, true);
  drawCenteredInBox(canvas_, layout_.historyBack, "BACK", false, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
}

void CalculatorApp::renderFuncs() {
  char right[24];
  std::snprintf(right, sizeof(right), "%d FUNCS", context_.functionCount);
  renderHeader("FUNCS", right);

  for (int row = 0; row < varsVisibleRows(); ++row) {
    const int index = funcsScroll_ + row;
    if (index >= context_.functionCount || !context_.functions[index].used) continue;
    const c::CalcRect box = funcsRowRect(row);
    canvas_.drawRect(box.x, box.y, box.w, box.h, 2, true);
    const c::CalcRect deleteBox{static_cast<int16_t>(box.x + box.w - 64), box.y, 64, box.h};
    canvas_.drawRect(deleteBox.x, deleteBox.y, deleteBox.w, deleteBox.h, 1, true);
    drawCenteredInBox(canvas_, deleteBox, "DEL", true, kKeyFonts,
                      static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
    const c::CalcRect textBox{box.x, box.y, static_cast<int16_t>(box.w - 64), box.h};
    const c::UserFunction& function = context_.functions[index];
    char line[192];
    int used = std::snprintf(line, sizeof(line), "%s(", function.name);
    for (int p = 0; p < function.paramCount && used > 0 && static_cast<size_t>(used) < sizeof(line); ++p) {
      const int written = std::snprintf(line + used, sizeof(line) - static_cast<size_t>(used), "%s%s",
                                        p == 0 ? "" : ",", function.params[p]);
      if (written <= 0 || static_cast<size_t>(written) >= sizeof(line) - static_cast<size_t>(used)) break;
      used += written;
    }
    if (used > 0 && static_cast<size_t>(used) < sizeof(line)) {
      std::snprintf(line + used, sizeof(line) - static_cast<size_t>(used), ") = %s", function.body);
    }
    drawLeftInBox(canvas_, textBox, 10, line, true, kHistoryTextFonts,
                  static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));
  }
  if (context_.functionCount == 0) {
    const c::CalcRect box{10, 64, static_cast<int16_t>(layout_.width - 20), 120};
    drawCenteredInBox(canvas_, box, "NO FUNCTIONS", true, kResultFonts,
                      static_cast<int>(sizeof(kResultFonts) / sizeof(kResultFonts[0])));
  }
  canvas_.drawRect(layout_.historyClear.x, layout_.historyClear.y, layout_.historyClear.w, layout_.historyClear.h, 2,
                   true);
  drawCenteredInBox(canvas_, layout_.historyClear, "CLEAR", true, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
  canvas_.fillRect(layout_.historyBack.x, layout_.historyBack.y, layout_.historyBack.w, layout_.historyBack.h, true);
  drawCenteredInBox(canvas_, layout_.historyBack, "BACK", false, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
}

void CalculatorApp::renderTable() {
  char right[24];
  std::snprintf(right, sizeof(right), "ROW %d", tableScroll_ + 1);
  renderHeader("TABLE", right);
  c::GraphExprSpan spans[c::kMaxGraphCurves];
  const int count =
      c::splitGraphExpressions(graphExpr_, static_cast<int>(std::strlen(graphExpr_)), spans, c::kMaxGraphCurves);
  bool functionY = false;
  bool functionX = false;
  bool sequence = false;
  c::ParsedStatement statement;
  c::GraphPlotInfo info;
  c::CalcError classifyError = c::CalcError::None;
  const char* tableSegment = graphExpr_;
  if (count > 0) {
    if (activeCurve_ >= count) activeCurve_ = 0;
    tableSegment = graphExpr_ + spans[activeCurve_].start;
    if (c::classifyGraphExpression(tableSegment, spans[activeCurve_].length, info, classifyError)) {
      if (info.kind == c::GraphPlotKind::FunctionY || info.kind == c::GraphPlotKind::FunctionX) {
        const bool parsed = c::parseStatement(tableSegment + info.exprStart[0], info.exprLength[0], ast_, statement) &&
                            statement.kind == c::StatementKind::Expression;
        functionY = parsed && info.kind == c::GraphPlotKind::FunctionY;
        functionX = parsed && info.kind == c::GraphPlotKind::FunctionX;
      } else if (info.kind == c::GraphPlotKind::Sequence) {
        sequence = c::parseStatement(tableSegment + info.exprStart[0], info.exprLength[0], ast_, statement) &&
                   statement.kind == c::StatementKind::Expression;
      }
    }
  }
  const c::GraphWindow window{config_.xmin, config_.xmax, config_.ymin, config_.ymax};
  char variable[32] = "n";
  double sequenceStart = 1.0;
  double sequenceEnd = 0.0;
  if (sequence) {
    sequence = readSequenceSetup(info, tableSegment, graphAst2_, context_, variable, sizeof(variable), sequenceStart,
                                 sequenceEnd);
  }
  int totalRows = 32;
  if (sequence) {
    totalRows = static_cast<int>(std::floor(sequenceEnd - sequenceStart + 1.5));
    if (totalRows < 1) totalRows = 1;
    if (totalRows > 256) totalRows = 256;
  }
  for (int row = 0; row < tableVisibleRows(); ++row) {
    const int rowIndex = tableScroll_ + row;
    if (rowIndex >= totalRows) break;
    const c::CalcRect box = tableRowRect(row);
    canvas_.drawRect(box.x, box.y, box.w, box.h, 2, true);
    if (!functionY && !functionX && !sequence) {
      drawCenteredInBox(canvas_, box, "NO SUPPORTED CURVE", true, kHistoryTextFonts,
                        static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));
      continue;
    }
    char first[24];
    char second[24];
    char labelFirst[8] = "x";
    char labelSecond[8] = "y";
    bool ok = false;
    if (functionY) {
      c::GraphSampleRow sample;
      c::ErrorInfo error;
      if (c::sampleGraphFunction(ast_, statement.root, context_, window, rowIndex, totalRows, sample, error)) {
        c::formatNumber(sample.x, first, sizeof(first), context_.format);
        c::formatNumber(sample.y, second, sizeof(second), context_.format);
        ok = true;
      }
    } else if (functionX) {
      const double yValue = window.ymin + (window.ymax - window.ymin) * static_cast<double>(rowIndex) /
                                              static_cast<double>(totalRows > 1 ? totalRows - 1 : 1);
      double xValue = 0.0;
      c::GraphEvalStatus status = c::GraphEvalStatus::Ok;
      c::ErrorInfo error;
      if (c::evaluateGraphExpression(ast_, statement.root, context_, static_cast<uint32_t>('y'), yValue, xValue, status,
                                     error)) {
        c::formatNumber(xValue, first, sizeof(first), context_.format);
        c::formatNumber(yValue, second, sizeof(second), context_.format);
        ok = true;
      }
    } else {
      const double n = sequenceStart + static_cast<double>(rowIndex);
      double value = 0.0;
      c::GraphEvalStatus status = c::GraphEvalStatus::Ok;
      c::ErrorInfo error;
      if (c::evaluateGraphExpressionNamed(ast_, statement.root, context_, variable,
                                          static_cast<int>(std::strlen(variable)), n, value, status, error)) {
        c::formatNumber(n, first, sizeof(first), context_.format);
        c::formatNumber(value, second, sizeof(second), context_.format);
        ok = true;
      }
      std::snprintf(labelFirst, sizeof(labelFirst), "n");
      std::snprintf(labelSecond, sizeof(labelSecond), "a(n)");
    }
    if (!ok) {
      std::snprintf(first, sizeof(first), "?");
      std::snprintf(second, sizeof(second), "?");
    }
    char line[96];
    std::snprintf(line, sizeof(line), "%s = %-12s %s = %s", labelFirst, first, labelSecond, second);
    drawLeftInBox(canvas_, box, 10, line, true, kHistoryTextFonts,
                  static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));
  }
  canvas_.drawRect(layout_.historyClear.x, layout_.historyClear.y, layout_.historyClear.w, layout_.historyClear.h, 2,
                   true);
  drawCenteredInBox(canvas_, layout_.historyClear, "NEXT", true, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
  canvas_.fillRect(layout_.historyBack.x, layout_.historyBack.y, layout_.historyBack.w, layout_.historyBack.h, true);
  drawCenteredInBox(canvas_, layout_.historyBack, "BACK", false, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
}

void CalculatorApp::renderGraphSettings() {
  renderHeader("GRAPH SETTINGS", "");
  const c::CalcRect infoBox{10, 62, static_cast<int16_t>(layout_.width - 20), 48};
  canvas_.drawRect(infoBox.x, infoBox.y, infoBox.w, infoBox.h, 2, true);
  char windowLine[96];
  formatWindowLine(config_, windowLine, sizeof(windowLine));
  drawLeftInBox(canvas_, infoBox, 8, windowLine, true, kHistoryTextFonts,
                static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));
  const c::CalcRect area{10, 122, static_cast<int16_t>(layout_.width - 20), 320};
  static constexpr const char* kLabels[8] = {"X IN", "X OUT", "Y IN", "Y OUT", "GRID", "TRIG", "FIT", "BACK"};
  for (int i = 0; i < 8; ++i) {
    const c::CalcRect box = c::gridCell(area, 4, 2, 8, i % 4, i / 4);
    canvas_.drawRect(box.x, box.y, box.w, box.h, 2, true);
    drawCenteredInBox(canvas_, box, kLabels[i], true, kKeyFonts,
                      static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
  }
  const c::CalcRect status{10, 460, static_cast<int16_t>(layout_.width - 20), 44};
  char gridLine[64];
  std::snprintf(gridLine, sizeof(gridLine), "GRID: %s", config_.graphGrid ? "ON" : "OFF");
  drawLeftInBox(canvas_, status, 8, gridLine, true, kHistoryTextFonts,
                static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));
}

void CalculatorApp::handleGraphSettingsInput(const cpapp::InputState& input) {
  if (!input.wasTapped()) return;
  const int x = input.touchX;
  const int y = input.touchY;
  const c::CalcRect area{10, 122, static_cast<int16_t>(layout_.width - 20), 320};
  int button = -1;
  for (int i = 0; i < 8; ++i) {
    if (c::contains(c::gridCell(area, 4, 2, 8, i % 4, i / 4), x, y)) {
      button = i;
      break;
    }
  }
  if (button < 0) return;
  c::GraphWindow window{config_.xmin, config_.xmax, config_.ymin, config_.ymax};
  switch (button) {
    case 0:
      c::zoomWindowX(window, 0.8);
      break;
    case 1:
      c::zoomWindowX(window, 1.25);
      break;
    case 2:
      c::zoomWindowY(window, 0.8);
      break;
    case 3:
      c::zoomWindowY(window, 1.25);
      break;
    case 4:
      config_.graphGrid = !config_.graphGrid;
      requestUpdate();
      return;
    case 5: {
      const double pi = 3.14159265358979323846;
      window = c::GraphWindow{-2.0 * pi, 2.0 * pi, -2.0, 2.0};
      break;
    }
    case 6:
      window = c::GraphWindow{};
      break;
    default:
      screen_ = Screen::Graph;
      requestUpdate();
      return;
  }
  if (c::windowValid(window)) {
    config_.xmin = window.xmin;
    config_.xmax = window.xmax;
    config_.ymin = window.ymin;
    config_.ymax = window.ymax;
  }
  requestUpdate();
}

void CalculatorApp::renderHelp() {
  char right[16];
  std::snprintf(right, sizeof(right), "%d/%d", helpPage_ + 1, kHelpPageCount);
  renderHeader("HELP", right);

  const c::CalcRect body{10, 64, static_cast<int16_t>(layout_.width - 20), 560};
  canvas_.drawRect(body.x, body.y, body.w, body.h, 2, true);
  for (int line = 0; line < 5; ++line) {
    const char* text = kHelpPages[helpPage_][line];
    if (text == nullptr || text[0] == '\0') continue;
    const c::CalcRect rowRect{static_cast<int16_t>(body.x + 10), static_cast<int16_t>(body.y + 14 + line * 52),
                              static_cast<int16_t>(body.w - 20), 44};
    drawLeftInBox(canvas_, rowRect, 0, text, true, kHelpFonts,
                  static_cast<int>(sizeof(kHelpFonts) / sizeof(kHelpFonts[0])));
  }
  canvas_.fillRect(layout_.historyBack.x, layout_.historyBack.y, layout_.historyBack.w, layout_.historyBack.h, true);
  drawCenteredInBox(canvas_, layout_.historyBack, helpPage_ + 1 < kHelpPageCount ? "NEXT" : "CLOSE", false, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
}

void CalculatorApp::render() {
  canvas_.clearScreen();
  switch (screen_) {
    case Screen::Main:
    case Screen::WindowEdit:
      renderMain();
      break;
    case Screen::Graph:
      renderGraph();
      break;
    case Screen::GraphSettings:
      renderGraphSettings();
      break;
    case Screen::History:
      renderHistory();
      break;
    case Screen::Vars:
      renderVars();
      break;
    case Screen::Funcs:
      renderFuncs();
      break;
    case Screen::Help:
      renderHelp();
      break;
    case Screen::Table:
      renderTable();
      break;
  }
  canvas_.display();
}

extern "C" int cp_app_entry(void) {
  uint8_t* framebuffer = cp_framebuffer();
  const int width = cp_framebuffer_width();
  const int height = cp_framebuffer_height();
  const int stride = cp_framebuffer_stride();
  if (framebuffer == nullptr || width <= 0 || height <= 0 || stride <= 0) {
    cp_request_exit(1);
    return 1;
  }

  freeink::ui::DisplayTarget displayTarget(framebuffer, static_cast<int16_t>(width), static_cast<int16_t>(height),
                                           static_cast<int16_t>(stride));
  calc::bindFonts(displayTarget);

  CalculatorApp* app = new (std::nothrow) CalculatorApp(displayTarget);
  if (app == nullptr) {
    cpapp::logError("CALC", "Out of memory starting Calculator");
    cp_request_exit(1);
    return 1;
  }
  const int result = app->run();
  delete app;
  return result;
}
