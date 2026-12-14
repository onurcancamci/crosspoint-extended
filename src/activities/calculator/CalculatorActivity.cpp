#include "CalculatorActivity.h"

#include <Arduino.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace c = calc;

namespace {

constexpr int kTabCount = 5;
constexpr const char* kTabLabels[kTabCount] = {"NUM", "OPS", "TRIG", "SYM", "FUNC"};
constexpr int kKeyFonts[] = {c::kFont10Bold, c::kFont8Bold, c::kFont8, c::kFont6};
constexpr int kInnerTabFonts[] = {c::kFont8Bold, c::kFont8, c::kFont6};
constexpr int kResultFonts[] = {c::kFont10Bold, c::kFont8Bold, c::kFont8, c::kFont6};
constexpr int kHistoryTextFonts[] = {c::kFont8, c::kFont6};
constexpr int kHelpFonts[] = {c::kFont8, c::kFont6};

constexpr int kHelpPageCount = 4;
constexpr const char* kHelpPages[kHelpPageCount][5] = {
    {"TEXT CALCULATOR", "Type expressions with the keypad.", "Use the left arrows to move the cursor.",
     "ENTER evaluates. Back returns to Apps.", ""},
    {"OPERATORS", "+  -  *  /  ^  !  %", "Implicit multiplication: 2pi, 2(3+4), 3sin(30)", "Unary minus: -2^2 = -4",
     ""},
    {"FUNCTIONS", "sqrt(81)  log(100)  ln(e)  sin(30)", "Angle mode: DEG / RAD / GRAD",
     "Variables: x, y, theta; assign with a = 5", "ans is the last result."},
    {"SOLVE AND GRAPH", "solve(x^2 - 4 = 0, x)", "Linear systems: solve(a + 5b = 10; 10a + b = 51)",
     "Graph y = f(x) or x = g(y); separate with ;.", "Matrices are not available yet."},
};

int textWidth(const GfxRenderer& renderer, const int fontId, const char* text) {
  return renderer.getTextWidth(fontId, text);
}

// Chooses the largest font that fits; when even the smallest overflows, copies
// a UTF-8-safe prefix with an ellipsis into `scratch`.
const char* fitText(const GfxRenderer& renderer, const char* text, const int maxWidth, const int* fonts,
                    const int fontCount, int& fontId, char* scratch, const size_t scratchSize) {
  for (int i = 0; i < fontCount; ++i) {
    if (textWidth(renderer, fonts[i], text) <= maxWidth) {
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
  while (used > 0 && textWidth(renderer, fontId, scratch) + textWidth(renderer, fontId, ellipsis) > maxWidth) {
    used = static_cast<size_t>(c::utf8PreviousBoundary(scratch, static_cast<int>(used)));
    scratch[used] = '\0';
  }
  if (textWidth(renderer, fontId, scratch) + textWidth(renderer, fontId, ellipsis) <= maxWidth &&
      used + 4 < scratchSize) {
    std::memcpy(scratch + used, ellipsis, 4);
  }
  return scratch;
}

void drawCenteredInBox(const GfxRenderer& renderer, const c::CalcRect& box, const char* text, const bool black,
                       const int* fonts, const int fontCount) {
  if (text == nullptr || text[0] == '\0') return;
  int fontId = fonts[fontCount - 1];
  char scratch[136];
  const char* fitted = fitText(renderer, text, box.w - 6, fonts, fontCount, fontId, scratch, sizeof(scratch));
  if (fitted[0] == '\0') return;
  const int width = textWidth(renderer, fontId, fitted);
  const int x = box.x + (box.w - width) / 2;
  c::drawTextCentered(renderer, fontId, x, box.y, box.h, fitted, black);
}

void drawLeftInBox(const GfxRenderer& renderer, const c::CalcRect& box, const int leftPad, const char* text,
                   const bool black, const int* fonts, const int fontCount) {
  if (text == nullptr || text[0] == '\0') return;
  int fontId = fonts[fontCount - 1];
  char scratch[136];
  const char* fitted = fitText(renderer, text, box.w - leftPad * 2, fonts, fontCount, fontId, scratch, sizeof(scratch));
  if (fitted[0] == '\0') return;
  c::drawTextCentered(renderer, fontId, box.x + leftPad, box.y, box.h, fitted, black);
}

void drawArrowGlyph(const GfxRenderer& renderer, const c::CalcRect& box, const int direction) {
  const int cx = box.x + box.w / 2;
  const int cy = box.y + box.h / 2;
  constexpr int kArm = 8;
  constexpr int kSpan = 16;
  for (int i = 0; i < kSpan; ++i) {
    const int half = (kArm * (i + 1)) / kSpan;
    switch (direction) {
      case 0:  // up
        renderer.fillRect(cx - half, cy - kSpan / 2 + i, half * 2 + 1, 1, true);
        break;
      case 1:  // down
        renderer.fillRect(cx - half, cy + kSpan / 2 - i, half * 2 + 1, 1, true);
        break;
      case 2:  // left
        renderer.fillRect(cx - kSpan / 2 + i, cy - half, 1, half * 2 + 1, true);
        break;
      default:  // right
        renderer.fillRect(cx + kSpan / 2 - i, cy - half, 1, half * 2 + 1, true);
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
  while (static_cast<int>(used) < length && used + 4 < capacity) {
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
  while (pos < length && used + 4 < capacity) {
    const int bytes = c::utf8CodepointBytes(source, length, pos);
    if (bytes <= 0 || used + static_cast<size_t>(bytes) >= capacity) break;
    std::memcpy(destination + used, source + start + pos, static_cast<size_t>(bytes));
    used += static_cast<size_t>(bytes);
    pos += bytes;
  }
  destination[used] = '\0';
}

void drawDottedLine(const GfxRenderer& renderer, const double x0, const double y0, const double x1, const double y1) {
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
    renderer.fillRect(x, y, 2, 2, true);
  }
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

std::unique_ptr<Activity> CalculatorActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<CalculatorActivity>(renderer, mappedInput);
}

void CalculatorActivity::onEnter() {
  Activity::onEnter();
  c::ensureFonts(renderer);
  layout_ = c::makeLayout(renderer.getScreenWidth(), renderer.getScreenHeight());

  const c::FontMetrics metrics = c::metricsFor(c::kFont10);
  const int advance = metrics.advanceX > 0 ? metrics.advanceX : 13;
  const int columns = c::editorTextWidth(layout_) / advance;
  editor_.setColumns(columns);
  editor_.clear();

  config_ = c::CalcConfig{};
  c::loadConfig(config_);
  context_ = c::EvalContext{};
  context_.angleMode = config_.angleMode;
  uint32_t seed = static_cast<uint32_t>(millis()) * 2654435761u + 1u;
  context_.rngState = seed != 0 ? seed : 1u;

  historyCount_ = c::loadHistory(history_, c::kMaxHistoryEntries);
  historyScroll_ = 0;
  varsScroll_ = 0;
  helpPage_ = 0;
  page_ = c::CalcPage::Num;
  innerIndex_ = 0;
  screen_ = Screen::Main;
  resultLine_[0] = '\0';
  heldArrow_ = 0xFF;
  requestUpdate();
}

void CalculatorActivity::onExit() {
  saveNow();
  Activity::onExit();
}

bool CalculatorActivity::handleHomeGesture() {
  saveNow();
  return false;
}

void CalculatorActivity::saveNow() {
  config_.angleMode = context_.angleMode;
  c::saveConfig(config_);
  c::saveHistory(history_, historyCount_);
}

const char* CalculatorActivity::currentAngleLabel() const {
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

const char* CalculatorActivity::keyLabel(const c::KeyDef& key, char* buffer, const size_t size) const {
  if (key.action == c::KeyAction::CycleAngle) {
    std::snprintf(buffer, size, "ANGLE: %s", currentAngleLabel());
    return buffer;
  }
  return key.label;
}

void CalculatorActivity::insertToken(const char* token) {
  if (token == nullptr) return;
  if (!editor_.insert(token)) {
    showError(c::CalcError::TooComplex);
    return;
  }
  requestUpdate();
}

void CalculatorActivity::showError(const c::CalcError code) {
  std::snprintf(resultLine_, sizeof(resultLine_), "ERR: %s", c::errorText(code));
}

void CalculatorActivity::addHistory(const char* expression, const char* result) {
  if (historyCount_ < c::kMaxHistoryEntries) ++historyCount_;
  for (int i = historyCount_ - 1; i > 0; --i) history_[i] = history_[i - 1];
  copyBoundedUtf8(history_[0].expression, sizeof(history_[0].expression), expression);
  copyBoundedUtf8(history_[0].result, sizeof(history_[0].result), result);
  historyScroll_ = 0;
}

void CalculatorActivity::evaluateInput() {
  if (editor_.length() == 0) return;
  const bool ok = c::evaluateStatement(editor_.text(), editor_.length(), context_, ast_, engineResult_);
  if (!ok) {
    showError(engineResult_.error.code);
    requestUpdate();
    return;
  }
  if (engineResult_.kind == c::StatementKind::Solve) {
    if (engineResult_.rootCount == 0) {
      char lo[40];
      char hi[40];
      c::formatNumber(engineResult_.solveLo, lo, sizeof(lo));
      c::formatNumber(engineResult_.solveHi, hi, sizeof(hi));
      std::snprintf(resultLine_, sizeof(resultLine_), "NO ROOTS IN [%s, %s]", lo, hi);
    } else if (engineResult_.rootVariableCount > 1) {
      int used = 0;
      for (int i = 0; i < engineResult_.rootCount && i < engineResult_.rootVariableCount; ++i) {
        char name[8] = {'x', '\0'};
        const int bytes = c::utf8EncodeCodepoint(engineResult_.rootVariables[i], name);
        name[bytes] = '\0';
        char number[40];
        c::formatNumber(engineResult_.roots[i], number, sizeof(number));
        if (used >= static_cast<int>(sizeof(resultLine_))) break;
        const int written = std::snprintf(resultLine_ + used, sizeof(resultLine_) - static_cast<size_t>(used),
                                          "%s%s = %s", i == 0 ? "" : ", ", name, number);
        if (written <= 0 || static_cast<size_t>(written) >= sizeof(resultLine_) - static_cast<size_t>(used)) break;
        used += written;
      }
    } else {
      char name[8] = {'x', '\0'};
      if (engineResult_.rootVariableCount > 0) {
        const int bytes = c::utf8EncodeCodepoint(engineResult_.rootVariables[0], name);
        name[bytes] = '\0';
      }
      int used = std::snprintf(resultLine_, sizeof(resultLine_), "%s = ", name);
      for (int i = 0; i < engineResult_.rootCount && used > 0 && static_cast<size_t>(used) < sizeof(resultLine_); ++i) {
        char number[40];
        c::formatNumber(engineResult_.roots[i], number, sizeof(number));
        const int written = std::snprintf(resultLine_ + used, sizeof(resultLine_) - static_cast<size_t>(used), "%s%s",
                                          i == 0 ? "" : ", ", number);
        if (written <= 0 || static_cast<size_t>(written) >= sizeof(resultLine_) - static_cast<size_t>(used)) break;
        used += written;
      }
    }
    addHistory(editor_.text(), resultLine_);
    requestUpdate();
    return;
  }
  char number[48];
  if (c::formatNumber(engineResult_.value, number, sizeof(number)) == 0) {
    std::snprintf(number, sizeof(number), "0");
  }
  if (engineResult_.kind == c::StatementKind::Assignment) {
    char name[8];
    const int bytes = c::utf8EncodeCodepoint(engineResult_.assignSymbol, name);
    name[bytes] = '\0';
    std::snprintf(resultLine_, sizeof(resultLine_), "%s = %s", name, number);
  } else {
    std::snprintf(resultLine_, sizeof(resultLine_), "= %s", number);
  }
  addHistory(editor_.text(), resultLine_);
  requestUpdate();
}

void CalculatorActivity::moveCursorByArrow(const int arrow) {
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

void CalculatorActivity::placeCursorAt(const int x, const int y) {
  const int row = (y - (layout_.editorBox.y + 8)) / c::editorRowHeight();
  if (row < 0 || row >= c::kEditorVisibleRows) return;
  const c::FontMetrics metrics = c::metricsFor(c::kFont10);
  const int advance = metrics.advanceX > 0 ? metrics.advanceX : 13;
  int column = (x - c::editorTextX(layout_) + advance / 2) / advance;
  if (column < 0) column = 0;
  editor_.moveCursorTo(editor_.viewportRow() + row, column);
}

void CalculatorActivity::activateKey(const c::KeyDef& key) {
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
    case c::KeyAction::OpenHelp:
      if (screen_ == Screen::WindowEdit) return;
      helpPage_ = 0;
      screen_ = Screen::Help;
      requestUpdate();
      return;
    case c::KeyAction::Back:
      if (screen_ == Screen::WindowEdit) {
        cancelWindowEdit();
        return;
      }
      saveNow();
      finish();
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
  }
}

bool CalculatorActivity::handleBack() {
  if (screen_ == Screen::Main) {
    saveNow();
    finish();
    return true;
  }
  if (screen_ == Screen::WindowEdit) {
    cancelWindowEdit();
    return true;
  }
  screen_ = Screen::Main;
  requestUpdate();
  return true;
}

void CalculatorActivity::handleMainTap(const int x, const int y) {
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

calc::CalcRect CalculatorActivity::historyRowRect(const int visibleRow) const {
  return c::CalcRect{10, static_cast<int16_t>(64 + visibleRow * 110), static_cast<int16_t>(layout_.width - 20), 104};
}

calc::CalcRect CalculatorActivity::varsRowRect(const int visibleRow) const {
  return c::CalcRect{10, static_cast<int16_t>(64 + visibleRow * 64), static_cast<int16_t>(layout_.width - 20), 56};
}

void CalculatorActivity::openGraph() {
  if (editor_.length() > 0) {
    copyBoundedUtf8(graphExpr_, sizeof(graphExpr_), editor_.text());
  }
  if (graphExpr_[0] == '\0') {
    std::snprintf(resultLine_, sizeof(resultLine_), "NO EXPRESSION");
    requestUpdate();
    return;
  }
  c::GraphExprSpan spans[3];
  const int count = c::splitGraphExpressions(graphExpr_, static_cast<int>(std::strlen(graphExpr_)), spans, 3);
  if (count == 0) {
    std::snprintf(resultLine_, sizeof(resultLine_), "NO EXPRESSION");
    requestUpdate();
    return;
  }
  for (int i = 0; i < count; ++i) {
    c::ParsedStatement statement;
    if (!c::parseStatement(graphExpr_ + spans[i].start, spans[i].length, ast_, statement)) {
      showError(statement.error.code);
      requestUpdate();
      return;
    }
    c::GraphCurveMode mode = c::GraphCurveMode::YOfX;
    c::CalcError modeError = c::CalcError::None;
    if (!c::graphCurveMode(statement, mode, modeError)) {
      showError(modeError);
      requestUpdate();
      return;
    }
  }
  page_ = c::CalcPage::Num;
  innerIndex_ = 0;
  screen_ = Screen::Graph;
  requestUpdate();
}

void CalculatorActivity::handleGraphInput() {
  int x = 0;
  int y = 0;
  if (!mappedInput.wasScreenTapped(x, y)) return;
  const int control = c::graphControlAt(layout_, x, y);
  if (control < 0) return;
  c::GraphWindow window{config_.xmin, config_.xmax, config_.ymin, config_.ymax};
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
    case 6:
      openWindowEdit();
      return;
    case 7:
      screen_ = Screen::Main;
      requestUpdate();
      return;
    default:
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

void CalculatorActivity::openWindowEdit() {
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

void CalculatorActivity::cancelWindowEdit() {
  editor_.setText(mainExprBackup_);
  copyBoundedUtf8(resultLine_, sizeof(resultLine_), mainResultBackup_);
  screen_ = Screen::Graph;
  requestUpdate();
}

void CalculatorActivity::applyWindowEdit() {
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

int CalculatorActivity::historyVisibleRows() const { return 5; }

int CalculatorActivity::varsVisibleRows() const { return 8; }

void CalculatorActivity::handleHistoryInput() {
  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Up) {
    const int maxScroll = historyCount_ > historyVisibleRows() ? historyCount_ - historyVisibleRows() : 0;
    if (historyScroll_ < maxScroll) {
      ++historyScroll_;
      requestUpdate();
    }
    return;
  }
  if (swipe == MappedInputManager::SwipeDir::Down) {
    if (historyScroll_ > 0) {
      --historyScroll_;
      requestUpdate();
    }
    return;
  }
  int x = 0;
  int y = 0;
  if (!mappedInput.wasScreenTapped(x, y)) return;
  if (c::contains(layout_.historyClear, x, y)) {
    historyCount_ = 0;
    historyScroll_ = 0;
    c::saveHistory(history_, historyCount_);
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

void CalculatorActivity::handleVarsInput() {
  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Up) {
    const int maxScroll = context_.variableCount > varsVisibleRows() ? context_.variableCount - varsVisibleRows() : 0;
    if (varsScroll_ < maxScroll) {
      ++varsScroll_;
      requestUpdate();
    }
    return;
  }
  if (swipe == MappedInputManager::SwipeDir::Down) {
    if (varsScroll_ > 0) {
      --varsScroll_;
      requestUpdate();
    }
    return;
  }
  int x = 0;
  int y = 0;
  if (!mappedInput.wasScreenTapped(x, y)) return;
  if (c::contains(layout_.historyBack, x, y)) {
    screen_ = Screen::Main;
    requestUpdate();
    return;
  }
  for (int row = 0; row < varsVisibleRows(); ++row) {
    if (!c::contains(varsRowRect(row), x, y)) continue;
    const int index = varsScroll_ + row;
    if (index < context_.variableCount) {
      char name[8];
      const int bytes = c::utf8EncodeCodepoint(context_.variables[index].symbol, name);
      name[bytes] = '\0';
      if (!editor_.insert(name)) {
        showError(c::CalcError::TooComplex);
      }
      screen_ = Screen::Main;
      requestUpdate();
    }
    return;
  }
}

void CalculatorActivity::handleHelpInput() {
  int x = 0;
  int y = 0;
  if (!mappedInput.wasScreenTapped(x, y)) return;
  if (helpPage_ + 1 < kHelpPageCount) {
    ++helpPage_;
  } else {
    screen_ = Screen::Main;
  }
  requestUpdate();
}

void CalculatorActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    handleBack();
    return;
  }
  if (screen_ == Screen::Main || screen_ == Screen::WindowEdit) {
    int x = 0;
    int y = 0;
    if (mappedInput.wasScreenTapped(x, y)) {
      handleMainTap(x, y);
      return;
    }

    // Arrow hold repeat: tap release is handled by handleMainTap, while a
    // stationary hold starts repeating after the initial delay.
    if (mappedInput.isScreenTouchHeld(x, y)) {
      const int arrow = c::arrowAt(layout_, x, y);
      if (arrow < 0) {
        heldArrow_ = 0xFF;
        return;
      }
      const unsigned long now = millis();
      if (heldArrow_ != static_cast<uint8_t>(arrow)) {
        heldArrow_ = static_cast<uint8_t>(arrow);
        lastRepeatMs_ = now;
        moveCursorByArrow(arrow);
        requestUpdate();
        mappedInput.swallowCurrentTouch();
        return;
      }
      if (now - lastRepeatMs_ >= 400) {
        lastRepeatMs_ = now - 320;
        moveCursorByArrow(arrow);
        requestUpdate();
        mappedInput.swallowCurrentTouch();
      }
      return;
    }
    heldArrow_ = 0xFF;
  } else if (screen_ == Screen::Graph) {
    handleGraphInput();
  } else if (screen_ == Screen::History) {
    handleHistoryInput();
  } else if (screen_ == Screen::Vars) {
    handleVarsInput();
  } else if (screen_ == Screen::Help) {
    handleHelpInput();
  }
}

void CalculatorActivity::renderHeader(const char* title, const char* right) {
  renderer.fillRect(0, 0, layout_.width, layout_.header.h, true);
  c::drawTextCentered(renderer, c::kFont10Bold, 16, 0, layout_.header.h, title, false);
  if (right != nullptr && right[0] != '\0') {
    const int width = renderer.getTextWidth(c::kFont8Bold, right);
    c::drawTextCentered(renderer, c::kFont8Bold, layout_.width - 16 - width, 0, layout_.header.h, right, false);
  }
}

void CalculatorActivity::renderArrowStrip() {
  for (int i = 0; i < 4; ++i) {
    const c::CalcRect& rect = layout_.arrows[i];
    renderer.drawRect(rect.x, rect.y, rect.w, rect.h, 2, true);
    drawArrowGlyph(renderer, rect, i);
  }
}

void CalculatorActivity::renderEditor() {
  const c::CalcRect& box = layout_.editorBox;
  renderer.drawRect(box.x, box.y, box.w, box.h, 2, true);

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
        c::drawTextCentered(renderer, c::kFont10, textX, rowTop, rowHeight, line, true);
      }
    }
    if (bufferRow == editor_.cursorRow()) {
      const c::FontMetrics metrics = c::metricsFor(c::kFont10);
      const int advance = metrics.advanceX > 0 ? metrics.advanceX : 13;
      const int cursorX = textX + editor_.cursorCol() * advance;
      renderer.fillRect(cursorX, rowTop + 14, 3, 32, true);
    }
  }

  if (editor_.rowCount() > c::kEditorVisibleRows) {
    const c::CalcRect track = c::editorScrollTrack(layout_);
    renderer.drawRect(track.x, track.y, track.w, track.h, 1, true);
    int thumbHeight = track.h * c::kEditorVisibleRows / editor_.rowCount();
    if (thumbHeight < 18) thumbHeight = 18;
    if (thumbHeight > track.h - 2) thumbHeight = track.h - 2;
    const int maxScroll = editor_.rowCount() - c::kEditorVisibleRows;
    const int thumbY = track.y + 1 + (track.h - thumbHeight - 2) * editor_.viewportRow() / maxScroll;
    renderer.fillRect(track.x + 1, thumbY, track.w - 2, thumbHeight, true);
  }
}

void CalculatorActivity::renderResult() {
  const c::CalcRect& box = layout_.result;
  renderer.drawRect(box.x, box.y, box.w, box.h, 2, true);
  if (resultLine_[0] != '\0') {
    drawLeftInBox(renderer, box, 8, resultLine_, true, kResultFonts,
                  static_cast<int>(sizeof(kResultFonts) / sizeof(kResultFonts[0])));
  }
}

void CalculatorActivity::renderTabs() {
  for (int i = 0; i < kTabCount; ++i) {
    const c::CalcRect& box = layout_.tabs[i];
    const bool active = static_cast<int>(page_) == i;
    if (active) {
      renderer.fillRect(box.x, box.y, box.w, box.h, true);
    } else {
      renderer.drawRect(box.x, box.y, box.w, box.h, 2, true);
    }
    drawCenteredInBox(renderer, box, kTabLabels[i], !active, kKeyFonts,
                      static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
  }
}

void CalculatorActivity::renderInnerTabs() {
  const int count = c::innerTabCount(page_);
  if (count <= 1) return;
  const c::KeyTab& tab = c::keyTab(page_);
  for (int i = 0; i < count; ++i) {
    const c::CalcRect box = c::innerTabRect(layout_, count, i);
    const bool active = static_cast<int>(innerIndex_) == i;
    if (active) {
      renderer.fillRect(box.x, box.y, box.w, box.h, true);
    } else {
      renderer.drawRect(box.x, box.y, box.w, box.h, 2, true);
    }
    drawCenteredInBox(renderer, box, tab.groups[i].label, !active, kInnerTabFonts,
                      static_cast<int>(sizeof(kInnerTabFonts) / sizeof(kInnerTabFonts[0])));
  }
}

void CalculatorActivity::renderKeypad() {
  const c::KeyGroup& page = c::keyGroup(page_, innerIndex_);
  const int count = c::keyCount(page);
  for (int i = 0; i < count; ++i) {
    const c::CalcRect box = c::keyRect(layout_, page_, innerIndex_, i);
    const c::KeyDef& key = page.keys[i];
    char labelBuf[24];
    const char* label = keyLabel(key, labelBuf, sizeof(labelBuf));
    const bool inverted =
        key.action == c::KeyAction::Evaluate ||
        (key.action == c::KeyAction::SetAngle && key.value == static_cast<uint8_t>(context_.angleMode));
    if (inverted) {
      renderer.fillRect(box.x, box.y, box.w, box.h, true);
    } else {
      renderer.drawRect(box.x, box.y, box.w, box.h, 2, true);
    }
    drawCenteredInBox(renderer, box, label, !inverted, kKeyFonts,
                      static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
  }
}

void CalculatorActivity::renderMain() {
  if (screen_ == Screen::WindowEdit) {
    renderHeader("WINDOW", "4 VALUES");
  } else {
    renderHeader("CALC", currentAngleLabel());
  }
  renderArrowStrip();
  renderEditor();
  renderResult();
  renderTabs();
  renderInnerTabs();
  renderKeypad();
}

void CalculatorActivity::renderGraph() {
  c::GraphExprSpan spans[3];
  const int expressionCount = c::splitGraphExpressions(graphExpr_, static_cast<int>(std::strlen(graphExpr_)), spans, 3);
  char right[24];
  if (expressionCount == 0) {
    std::snprintf(right, sizeof(right), "NO EXPR");
  } else {
    std::snprintf(right, sizeof(right), "%d CURVE%s", expressionCount, expressionCount == 1 ? "" : "S");
  }
  renderHeader("GRAPH", right);

  const c::CalcRect& plot = layout_.graphPlot;
  renderer.drawRect(plot.x, plot.y, plot.w, plot.h, 2, true);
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

  // Dotted grid.
  int guard = 0;
  for (double value = std::ceil(window.xmin / xStep) * xStep; value <= window.xmax + xStep * 1e-6 && guard < 64;
       value += xStep, ++guard) {
    if (std::fabs(value) < xStep * 1e-6) continue;
    const double px = ix + (value - window.xmin) / xSpan * (iw - 1);
    drawDottedLine(renderer, px, iy, px, iy + ih - 1);
  }
  guard = 0;
  for (double value = std::ceil(window.ymin / yStep) * yStep; value <= window.ymax + yStep * 1e-6 && guard < 64;
       value += yStep, ++guard) {
    if (std::fabs(value) < yStep * 1e-6) continue;
    const double py = iy + ih - 1 - (value - window.ymin) / ySpan * (ih - 1);
    drawDottedLine(renderer, ix, py, ix + iw - 1, py);
  }

  const bool xAxisVisible = window.ymin <= 0.0 && window.ymax >= 0.0;
  const bool yAxisVisible = window.xmin <= 0.0 && window.xmax >= 0.0;
  const int xAxisY =
      xAxisVisible ? static_cast<int>(std::lround(iy + ih - 1 - (0.0 - window.ymin) / ySpan * (ih - 1))) : -1;
  const int yAxisX = yAxisVisible ? static_cast<int>(std::lround(ix + (0.0 - window.xmin) / xSpan * (iw - 1))) : -1;
  if (xAxisVisible) renderer.drawLine(ix, xAxisY, ix + iw - 1, xAxisY, 2, true);
  if (yAxisVisible) renderer.drawLine(yAxisX, iy, yAxisX, iy + ih - 1, 2, true);

  // Tick labels.
  guard = 0;
  for (double value = std::ceil(window.xmin / xStep) * xStep; value <= window.xmax + xStep * 1e-6 && guard < 64;
       value += xStep, ++guard) {
    if (std::fabs(value) < xStep * 1e-6) continue;
    char label[24];
    c::formatNumber(value, label, sizeof(label), 3);
    const int px = static_cast<int>(std::lround(ix + (value - window.xmin) / xSpan * (iw - 1)));
    const int width = renderer.getTextWidth(c::kFont6, label);
    int labelX = px - width / 2;
    if (labelX < ix) labelX = ix;
    if (labelX + width > ix + iw) labelX = ix + iw - width;
    const int labelY = xAxisVisible && xAxisY + 18 < iy + ih ? xAxisY + 2 : iy + ih - 18;
    c::drawTextCentered(renderer, c::kFont6, labelX, labelY, 16, label, true);
  }
  guard = 0;
  for (double value = std::ceil(window.ymin / yStep) * yStep; value <= window.ymax + yStep * 1e-6 && guard < 64;
       value += yStep, ++guard) {
    if (std::fabs(value) < yStep * 1e-6) continue;
    char label[24];
    c::formatNumber(value, label, sizeof(label), 3);
    const int py = static_cast<int>(std::lround(iy + ih - 1 - (value - window.ymin) / ySpan * (ih - 1)));
    const int width = renderer.getTextWidth(c::kFont6, label);
    int labelX = yAxisVisible ? yAxisX - width - 4 : ix + 4;
    if (labelX < ix) labelX = ix;
    c::drawTextCentered(renderer, c::kFont6, labelX, py - 8, 16, label, true);
  }

  // Curves.
  c::GraphCurveMode curveModes[3] = {c::GraphCurveMode::YOfX, c::GraphCurveMode::YOfX, c::GraphCurveMode::YOfX};
  bool curveExplicit[3] = {false, false, false};
  bool curveValid[3] = {false, false, false};
  for (int i = 0; i < expressionCount; ++i) {
    c::ParsedStatement statement;
    if (!c::parseStatement(graphExpr_ + spans[i].start, spans[i].length, ast_, statement)) continue;
    c::CalcError modeError = c::CalcError::None;
    if (!c::graphCurveMode(statement, curveModes[i], modeError)) continue;
    curveExplicit[i] = statement.kind == c::StatementKind::Assignment;
    curveValid[i] = true;
  }

  for (int curveIndex = 0; curveIndex < expressionCount; ++curveIndex) {
    if (!curveValid[curveIndex]) continue;
    c::ParsedStatement statement;
    if (!c::parseStatement(graphExpr_ + spans[curveIndex].start, spans[curveIndex].length, ast_, statement)) continue;
    const bool yOfX = curveModes[curveIndex] == c::GraphCurveMode::YOfX;
    const uint32_t variableSymbol = static_cast<uint32_t>(yOfX ? 'x' : 'y');
    const int sampleCount = yOfX ? iw : ih;
    if (sampleCount <= 1) continue;
    bool prevValid = false;
    double prevVariableValue = 0.0;
    double prevPx = 0.0;
    double prevPy = 0.0;
    for (int sample = 0; sample < sampleCount; ++sample) {
      const double t = static_cast<double>(sample) / static_cast<double>(sampleCount - 1);
      double variableValue = 0.0;
      if (yOfX) {
        variableValue = window.xmin + xSpan * t;
      } else {
        variableValue = window.ymax - ySpan * t;
      }
      double evaluated = 0.0;
      c::ErrorInfo error;
      c::GraphEvalStatus status = c::GraphEvalStatus::Ok;
      if (!c::evaluateGraphExpression(ast_, statement.root, context_, variableSymbol, variableValue, evaluated, status,
                                      error)) {
        prevValid = false;
        if (status == c::GraphEvalStatus::Fatal) break;
        continue;
      }
      double px = 0.0;
      double py = 0.0;
      if (yOfX) {
        px = static_cast<double>(ix + sample);
        py = static_cast<double>(iy + ih - 1) + (-(evaluated - window.ymin) / ySpan) * static_cast<double>(ih - 1);
      } else {
        px = static_cast<double>(ix) + ((evaluated - window.xmin) / xSpan) * static_cast<double>(iw - 1);
        py = static_cast<double>(iy + sample);
      }
      if (prevValid) {
        const double jump = yOfX ? std::fabs(evaluated - prevVariableValue) : std::fabs(evaluated - prevVariableValue);
        const double limit = yOfX ? 2.0 * ySpan : 2.0 * xSpan;
        if (jump <= limit) {
          double ox0 = 0.0;
          double oy0 = 0.0;
          double ox1 = 0.0;
          double oy1 = 0.0;
          const bool dashVisible = curveIndex == 0 || ((sample / 4) % 2) == 0;
          if (dashVisible &&
              c::clipSegment(prevPx, prevPy, px, py, ix, ix + iw - 1, iy, iy + ih - 1, ox0, oy0, ox1, oy1)) {
            const int ix0 = static_cast<int>(std::lround(ox0));
            const int iy0 = static_cast<int>(std::lround(oy0));
            const int ix1 = static_cast<int>(std::lround(ox1));
            const int iy1 = static_cast<int>(std::lround(oy1));
            if (yOfX) {
              renderer.drawLine(ix0, iy0, ix1, iy1, curveIndex == 0 ? 3 : 2, true);
            } else {
              const int half = curveIndex == 0 ? 1 : 0;
              for (int offset = -half; offset <= half; ++offset) {
                renderer.drawLine(ix0 + offset, iy0, ix1 + offset, iy1, true);
              }
            }
          }
        }
      }
      prevValid = true;
      prevVariableValue = evaluated;
      prevPx = px;
      prevPy = py;
    }
  }

  // Legend.
  if (expressionCount > 0) {
    const int legendHeight = 10 + expressionCount * 20;
    const c::CalcRect legend{static_cast<int16_t>(plot.x + 8), static_cast<int16_t>(plot.y + 8), 224,
                             static_cast<int16_t>(legendHeight)};
    renderer.fillRect(legend.x, legend.y, legend.w, legend.h, false);
    renderer.drawRect(legend.x, legend.y, legend.w, legend.h, 2, true);
    for (int i = 0; i < expressionCount; ++i) {
      char line[80];
      char expr[72];
      copySpanBounded(expr, sizeof(expr), graphExpr_, spans[i].start, spans[i].length);
      if (curveExplicit[i]) {
        std::snprintf(line, sizeof(line), "%s", expr);
      } else {
        std::snprintf(line, sizeof(line), "y = %s", expr);
      }
      const c::CalcRect lineRect{static_cast<int16_t>(legend.x + 6), static_cast<int16_t>(legend.y + 5 + i * 20),
                                 static_cast<int16_t>(legend.w - 12), 18};
      drawLeftInBox(renderer, lineRect, 0, line, true, kHistoryTextFonts,
                    static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));
    }
  }

  char windowLine[96];
  formatWindowLine(config_, windowLine, sizeof(windowLine));
  renderer.drawRect(layout_.graphWindow.x, layout_.graphWindow.y, layout_.graphWindow.w, layout_.graphWindow.h, 2,
                    true);
  drawLeftInBox(renderer, layout_.graphWindow, 8, windowLine, true, kResultFonts,
                static_cast<int>(sizeof(kResultFonts) / sizeof(kResultFonts[0])));

  static constexpr const char* kControlLabels[8] = {nullptr,       nullptr,  nullptr,  nullptr,
                                                    "ZOOM â", "ZOOM +", "WINDOW", "BACK"};
  static constexpr int kArrowDirections[4] = {2, 3, 0, 1};
  for (int i = 0; i < 8; ++i) {
    const c::CalcRect box = c::graphControlRect(layout_, i);
    renderer.drawRect(box.x, box.y, box.w, box.h, 2, true);
    if (i < 4) {
      drawArrowGlyph(renderer, box, kArrowDirections[i]);
    } else {
      drawCenteredInBox(renderer, box, kControlLabels[i], true, kKeyFonts,
                        static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
    }
  }
}

void CalculatorActivity::renderHistory() {
  char right[24];
  std::snprintf(right, sizeof(right), "%d ITEMS", historyCount_);
  renderHeader("HISTORY", right);

  for (int row = 0; row < historyVisibleRows(); ++row) {
    const int index = historyScroll_ + row;
    if (index >= historyCount_) continue;
    const c::CalcRect box = historyRowRect(row);
    renderer.drawRect(box.x, box.y, box.w, box.h, 2, true);
    c::CalcRect exprBox{box.x, static_cast<int16_t>(box.y + 4), box.w, 42};
    c::CalcRect resultBox{box.x, static_cast<int16_t>(box.y + 46), box.w, 54};
    drawLeftInBox(renderer, exprBox, 10, history_[index].expression, true, kHistoryTextFonts,
                  static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));
    drawLeftInBox(renderer, resultBox, 10, history_[index].result, true, kResultFonts,
                  static_cast<int>(sizeof(kResultFonts) / sizeof(kResultFonts[0])));
  }
  if (historyCount_ == 0) {
    const c::CalcRect list = layout_.historyList;
    drawCenteredInBox(renderer, list, "NO HISTORY", true, kResultFonts,
                      static_cast<int>(sizeof(kResultFonts) / sizeof(kResultFonts[0])));
  }

  renderer.drawRect(layout_.historyClear.x, layout_.historyClear.y, layout_.historyClear.w, layout_.historyClear.h, 2,
                    true);
  drawCenteredInBox(renderer, layout_.historyClear, "CLEAR", true, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
  renderer.fillRect(layout_.historyBack.x, layout_.historyBack.y, layout_.historyBack.w, layout_.historyBack.h, true);
  drawCenteredInBox(renderer, layout_.historyBack, "BACK", false, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
}

void CalculatorActivity::renderVars() {
  char right[24];
  std::snprintf(right, sizeof(right), "%d VARS", context_.variableCount);
  renderHeader("VARS", right);

  for (int row = 0; row < varsVisibleRows(); ++row) {
    const int index = varsScroll_ + row;
    if (index >= context_.variableCount) continue;
    const c::CalcRect box = varsRowRect(row);
    renderer.drawRect(box.x, box.y, box.w, box.h, 2, true);
    char name[8];
    const int bytes = c::utf8EncodeCodepoint(context_.variables[index].symbol, name);
    name[bytes] = '\0';
    char number[40];
    c::formatNumber(context_.variables[index].value, number, sizeof(number));
    char line[72];
    std::snprintf(line, sizeof(line), "%s = %s", name, number);
    drawLeftInBox(renderer, box, 10, line, true, kHistoryTextFonts,
                  static_cast<int>(sizeof(kHistoryTextFonts) / sizeof(kHistoryTextFonts[0])));
  }
  if (context_.variableCount == 0) {
    const c::CalcRect box{10, 64, static_cast<int16_t>(layout_.width - 20), 120};
    drawCenteredInBox(renderer, box, "NO VARIABLES", true, kResultFonts,
                      static_cast<int>(sizeof(kResultFonts) / sizeof(kResultFonts[0])));
  }
  renderer.fillRect(layout_.historyBack.x, layout_.historyBack.y, layout_.historyBack.w, layout_.historyBack.h, true);
  drawCenteredInBox(renderer, layout_.historyBack, "BACK", false, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
}

void CalculatorActivity::renderHelp() {
  char right[16];
  std::snprintf(right, sizeof(right), "%d/%d", helpPage_ + 1, kHelpPageCount);
  renderHeader("HELP", right);

  const c::CalcRect body{10, 64, static_cast<int16_t>(layout_.width - 20), 560};
  renderer.drawRect(body.x, body.y, body.w, body.h, 2, true);
  for (int line = 0; line < 5; ++line) {
    const char* text = kHelpPages[helpPage_][line];
    if (text == nullptr || text[0] == '\0') continue;
    const c::CalcRect rowRect{static_cast<int16_t>(body.x + 10), static_cast<int16_t>(body.y + 14 + line * 52),
                              static_cast<int16_t>(body.w - 20), 44};
    drawLeftInBox(renderer, rowRect, 0, text, true, kHelpFonts,
                  static_cast<int>(sizeof(kHelpFonts) / sizeof(kHelpFonts[0])));
  }
  renderer.fillRect(layout_.historyBack.x, layout_.historyBack.y, layout_.historyBack.w, layout_.historyBack.h, true);
  drawCenteredInBox(renderer, layout_.historyBack, helpPage_ + 1 < kHelpPageCount ? "NEXT" : "CLOSE", false, kKeyFonts,
                    static_cast<int>(sizeof(kKeyFonts) / sizeof(kKeyFonts[0])));
}

void CalculatorActivity::render(RenderLock&&) {
  renderer.clearScreen();
  switch (screen_) {
    case Screen::Main:
    case Screen::WindowEdit:
      renderMain();
      break;
    case Screen::Graph:
      renderGraph();
      break;
    case Screen::History:
      renderHistory();
      break;
    case Screen::Vars:
      renderVars();
      break;
    case Screen::Help:
      renderHelp();
      break;
  }
  renderer.displayBuffer();
}
