#pragma once

#include <cstdint>

#include "CalcKeys.h"

namespace calc {

struct CalcRect {
  int16_t x = 0;
  int16_t y = 0;
  int16_t w = 0;
  int16_t h = 0;
};

constexpr bool contains(const CalcRect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}

constexpr int16_t rightOf(const CalcRect& r) { return static_cast<int16_t>(r.x + r.w); }
constexpr int16_t bottomOf(const CalcRect& r) { return static_cast<int16_t>(r.y + r.h); }

struct CalcLayout {
  int width = 480;
  int height = 800;
  CalcRect header;
  CalcRect editorBox;
  CalcRect editorText;
  CalcRect arrows[4];
  CalcRect result;
  CalcRect tabs[5];
  CalcRect innerTabBar;
  CalcRect keypad;
  CalcRect keypadNoInner;
  CalcRect keypadWithInner;
  // Graph screen.
  CalcRect graphPlot;
  CalcRect graphLegend;
  CalcRect graphStatus;
  CalcRect graphWindow;
  CalcRect graphControls;
  // History screen.
  CalcRect historyList;
  CalcRect historyClear;
  CalcRect historyBack;
};

CalcLayout makeLayout(int width, int height);

// Editor metrics in panel pixels.
int editorTextX(const CalcLayout& layout);
int editorTextWidth(const CalcLayout& layout);
int editorRowTop(const CalcLayout& layout, int visibleRow);
int editorRowHeight();
CalcRect editorScrollTrack(const CalcLayout& layout);

CalcRect gridCell(const CalcRect& area, int cols, int rows, int gap, int col, int row);

int innerTabCount(CalcPage page);
CalcRect innerTabRect(const CalcLayout& layout, int count, int index);
int innerTabAt(const CalcLayout& layout, int count, int x, int y);

CalcRect keyRect(const CalcLayout& layout, CalcPage page, int innerIndex, int index);
// Returns -1 for gaps/outside.
int keyAt(const CalcLayout& layout, CalcPage page, int innerIndex, int x, int y);
// Legacy helpers for the first inner group (used by callers/tests that only
// inspect the primary page).
CalcRect keyRect(const CalcLayout& layout, CalcPage page, int index);
int keyAt(const CalcLayout& layout, CalcPage page, int x, int y);
int keyCount(CalcPage page);

CalcRect tabRect(const CalcLayout& layout, int index);
int tabAt(const CalcLayout& layout, int x, int y);

CalcRect arrowRect(const CalcLayout& layout, int index);
int arrowAt(const CalcLayout& layout, int x, int y);

CalcRect graphControlRect(const CalcLayout& layout, int index);
int graphControlAt(const CalcLayout& layout, int x, int y);

}  // namespace calc
