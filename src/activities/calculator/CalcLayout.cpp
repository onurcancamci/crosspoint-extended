#include "CalcLayout.h"

namespace calc {
namespace {

CalcRect splitCell(const CalcRect& area, const int cols, const int rows, const int gap, const int col, const int row) {
  const int usableW = area.w - (cols - 1) * gap;
  const int usableH = area.h - (rows - 1) * gap;
  const int baseW = usableW / cols;
  const int extraW = usableW % cols;
  const int baseH = usableH / rows;
  const int extraH = usableH % rows;

  int x = area.x;
  for (int i = 0; i < col; ++i) x += baseW + (i < extraW ? 1 : 0) + gap;
  int y = area.y;
  for (int i = 0; i < row; ++i) y += baseH + (i < extraH ? 1 : 0) + gap;
  return CalcRect{static_cast<int16_t>(x), static_cast<int16_t>(y),
                  static_cast<int16_t>(baseW + (col < extraW ? 1 : 0)),
                  static_cast<int16_t>(baseH + (row < extraH ? 1 : 0))};
}

}  // namespace

CalcLayout makeLayout(const int width, const int height) {
  CalcLayout layout;
  layout.width = width;
  layout.height = height;
  const int16_t w = static_cast<int16_t>(width);
  const int16_t margin = 10;

  layout.header = CalcRect{0, 0, w, 52};

  layout.editorBox = CalcRect{64, 60, static_cast<int16_t>(width - 74), 256};
  layout.editorText = CalcRect{64, 64, static_cast<int16_t>(width - 64 - 18), 244};
  for (int i = 0; i < 4; ++i) {
    layout.arrows[i] = CalcRect{10, static_cast<int16_t>(60 + i * 65), 48, 61};
  }

  layout.result = CalcRect{margin, 324, static_cast<int16_t>(width - 2 * margin), 40};

  const CalcRect tabArea{margin, 372, static_cast<int16_t>(width - 2 * margin), 44};
  for (int i = 0; i < 5; ++i) {
    layout.tabs[i] = splitCell(tabArea, 5, 1, 4, i, 0);
  }

  layout.keypad =
      CalcRect{margin, 424, static_cast<int16_t>(width - 2 * margin), static_cast<int16_t>(height - 10 - 424)};

  // Graph screen.
  layout.graphPlot = CalcRect{margin, 60, static_cast<int16_t>(width - 2 * margin), 560};
  layout.graphLegend = CalcRect{18, 68, 206, 44};
  layout.graphWindow = CalcRect{margin, 628, static_cast<int16_t>(width - 2 * margin), 40};
  layout.graphControls =
      CalcRect{margin, 676, static_cast<int16_t>(width - 2 * margin), static_cast<int16_t>(height - 10 - 676)};

  // History screen uses five fixed rows in the current mockup.
  layout.historyList = CalcRect{margin, 64, static_cast<int16_t>(width - 2 * margin), 576};
  layout.historyClear = CalcRect{margin, 660, static_cast<int16_t>(width - 2 * margin), 56};
  layout.historyBack = CalcRect{margin, 724, static_cast<int16_t>(width - 2 * margin), 64};
  return layout;
}

int editorTextX(const CalcLayout& layout) { return layout.editorBox.x + 14; }

int editorTextWidth(const CalcLayout& layout) { return layout.editorBox.w - 14 - 18; }

int editorRowTop(const CalcLayout& layout, const int visibleRow) { return layout.editorBox.y + 8 + visibleRow * 60; }

int editorRowHeight() { return 60; }

CalcRect editorScrollTrack(const CalcLayout& layout) {
  return CalcRect{static_cast<int16_t>(layout.editorBox.x + layout.editorBox.w - 10),
                  static_cast<int16_t>(layout.editorBox.y + 8), 4, static_cast<int16_t>(layout.editorBox.h - 16)};
}

CalcRect gridCell(const CalcRect& area, const int cols, const int rows, const int gap, const int col, const int row) {
  return splitCell(area, cols, rows, gap, col, row);
}

int keyCount(const CalcPage page) {
  const KeyPage& p = keyPage(page);
  return static_cast<int>(p.cols) * static_cast<int>(p.rows);
}

CalcRect keyRect(const CalcLayout& layout, const CalcPage page, const int index) {
  const KeyPage& p = keyPage(page);
  if (index < 0 || index >= keyCount(page)) return CalcRect{};
  const int gap = p.cols == 2 ? 8 : 4;
  return splitCell(layout.keypad, p.cols, p.rows, gap, index % p.cols, index / p.cols);
}

int keyAt(const CalcLayout& layout, const CalcPage page, const int x, const int y) {
  const KeyPage& p = keyPage(page);
  const int cols = p.cols;
  const int rows = p.rows;
  const int gap = cols == 2 ? 8 : 4;
  for (int row = 0; row < rows; ++row) {
    for (int col = 0; col < cols; ++col) {
      const CalcRect r = splitCell(layout.keypad, cols, rows, gap, col, row);
      if (contains(r, x, y)) return row * cols + col;
    }
  }
  return -1;
}

CalcRect tabRect(const CalcLayout& layout, const int index) {
  if (index < 0 || index >= 5) return CalcRect{};
  return layout.tabs[index];
}

int tabAt(const CalcLayout& layout, const int x, const int y) {
  for (int i = 0; i < 5; ++i) {
    if (contains(layout.tabs[i], x, y)) return i;
  }
  return -1;
}

CalcRect arrowRect(const CalcLayout& layout, const int index) {
  if (index < 0 || index >= 4) return CalcRect{};
  return layout.arrows[index];
}

int arrowAt(const CalcLayout& layout, const int x, const int y) {
  for (int i = 0; i < 4; ++i) {
    if (contains(layout.arrows[i], x, y)) return i;
  }
  return -1;
}

CalcRect graphControlRect(const CalcLayout& layout, const int index) {
  if (index < 0 || index >= 8) return CalcRect{};
  return splitCell(layout.graphControls, 4, 2, 6, index % 4, index / 4);
}

int graphControlAt(const CalcLayout& layout, const int x, const int y) {
  for (int i = 0; i < 8; ++i) {
    if (contains(graphControlRect(layout, i), x, y)) return i;
  }
  return -1;
}

}  // namespace calc
