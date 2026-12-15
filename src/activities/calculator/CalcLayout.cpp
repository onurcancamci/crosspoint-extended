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

  layout.editorBox = CalcRect{64, 60, static_cast<int16_t>(width - 74), 224};
  layout.editorText = CalcRect{64, 64, static_cast<int16_t>(width - 64 - 18), 212};
  for (int i = 0; i < 4; ++i) {
    layout.arrows[i] = CalcRect{10, static_cast<int16_t>(60 + i * 57), 48, 53};
  }

  layout.result = CalcRect{margin, 292, static_cast<int16_t>(width - 2 * margin), 36};

  const CalcRect tabArea{margin, 336, static_cast<int16_t>(width - 2 * margin), 44};
  for (int i = 0; i < 5; ++i) {
    layout.tabs[i] = splitCell(tabArea, 5, 1, 4, i, 0);
  }

  layout.innerTabBar = CalcRect{margin, 384, static_cast<int16_t>(width - 2 * margin), 44};
  layout.keypadNoInner =
      CalcRect{margin, 384, static_cast<int16_t>(width - 2 * margin), static_cast<int16_t>(height - 10 - 384)};
  layout.keypadWithInner =
      CalcRect{margin, 436, static_cast<int16_t>(width - 2 * margin), static_cast<int16_t>(height - 10 - 436)};
  layout.keypad = layout.keypadNoInner;

  // Graph screen: plot, status, window summary, 12 analysis control cells.
  layout.graphPlot = CalcRect{margin, 60, static_cast<int16_t>(width - 2 * margin), 420};
  layout.graphLegend = CalcRect{18, 68, 206, 44};
  layout.graphStatus = CalcRect{margin, 488, static_cast<int16_t>(width - 2 * margin), 36};
  layout.graphWindow = CalcRect{margin, 532, static_cast<int16_t>(width - 2 * margin), 40};
  layout.graphControls =
      CalcRect{margin, 580, static_cast<int16_t>(width - 2 * margin), static_cast<int16_t>(height - 10 - 580)};

  // History screen uses five fixed rows in the current mockup.
  layout.historyList = CalcRect{margin, 64, static_cast<int16_t>(width - 2 * margin), 576};
  layout.historyClear = CalcRect{margin, 660, static_cast<int16_t>(width - 2 * margin), 56};
  layout.historyBack = CalcRect{margin, 724, static_cast<int16_t>(width - 2 * margin), 64};
  return layout;
}

int editorTextX(const CalcLayout& layout) { return layout.editorBox.x + 14; }

int editorTextWidth(const CalcLayout& layout) { return layout.editorBox.w - 14 - 18; }

int editorRowTop(const CalcLayout& layout, const int visibleRow) { return layout.editorBox.y + 6 + visibleRow * 54; }

int editorRowHeight() { return 54; }

CalcRect editorScrollTrack(const CalcLayout& layout) {
  return CalcRect{static_cast<int16_t>(layout.editorBox.x + layout.editorBox.w - 10),
                  static_cast<int16_t>(layout.editorBox.y + 8), 4, static_cast<int16_t>(layout.editorBox.h - 16)};
}

CalcRect gridCell(const CalcRect& area, const int cols, const int rows, const int gap, const int col, const int row) {
  return splitCell(area, cols, rows, gap, col, row);
}

int innerTabCount(const CalcPage page) { return static_cast<int>(keyTab(page).count); }

CalcRect innerTabRect(const CalcLayout& layout, const int count, const int index) {
  if (count <= 1 || index < 0 || index >= count) return CalcRect{};
  return splitCell(layout.innerTabBar, count, 1, 4, index, 0);
}

int innerTabAt(const CalcLayout& layout, const int count, const int x, const int y) {
  for (int i = 0; i < count; ++i) {
    if (contains(innerTabRect(layout, count, i), x, y)) return i;
  }
  return -1;
}

int keyCount(const CalcPage page) { return keyCount(keyGroup(page, 0)); }

CalcRect keyRect(const CalcLayout& layout, const CalcPage page, const int innerIndex, const int index) {
  const KeyGroup& group = keyGroup(page, innerIndex);
  const int count = keyCount(group);
  if (index < 0 || index >= count) return CalcRect{};
  const CalcRect& area = innerTabCount(page) > 1 ? layout.keypadWithInner : layout.keypadNoInner;
  const int gap = group.cols == 2 ? 8 : 4;
  return splitCell(area, group.cols, group.rows, gap, index % group.cols, index / group.cols);
}

int keyAt(const CalcLayout& layout, const CalcPage page, const int innerIndex, const int x, const int y) {
  const KeyGroup& group = keyGroup(page, innerIndex);
  const CalcRect& area = innerTabCount(page) > 1 ? layout.keypadWithInner : layout.keypadNoInner;
  const int gap = group.cols == 2 ? 8 : 4;
  for (int row = 0; row < group.rows; ++row) {
    for (int col = 0; col < group.cols; ++col) {
      const CalcRect r = splitCell(area, group.cols, group.rows, gap, col, row);
      if (contains(r, x, y)) return row * group.cols + col;
    }
  }
  return -1;
}

CalcRect keyRect(const CalcLayout& layout, const CalcPage page, const int index) {
  return keyRect(layout, page, 0, index);
}

int keyAt(const CalcLayout& layout, const CalcPage page, const int x, const int y) {
  return keyAt(layout, page, 0, x, y);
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
  if (index < 0 || index >= 16) return CalcRect{};
  return splitCell(layout.graphControls, 4, 4, 6, index % 4, index / 4);
}

int graphControlAt(const CalcLayout& layout, const int x, const int y) {
  for (int i = 0; i < 16; ++i) {
    if (contains(graphControlRect(layout, i), x, y)) return i;
  }
  return -1;
}

}  // namespace calc
