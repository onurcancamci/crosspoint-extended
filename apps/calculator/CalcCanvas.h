#pragma once

#include <FreeInkUIDisplayTarget.h>

#include "CalcFonts.h"

namespace calc {

// Small drawing adapter over the app SDK's FreeInkUI DisplayTarget. It keeps
// the calculator's original 2D drawing vocabulary (inside-stroked boxes, thick
// lines, top-of-line text placement) while rendering directly into the shared
// 1-bit framebuffer.
class CalcCanvas {
 public:
  explicit CalcCanvas(freeink::ui::DisplayTarget& target) : target_(target) {}

  void clearScreen();
  void fillRect(int x, int y, int w, int h, bool black);
  void drawRect(int x, int y, int w, int h, int thickness, bool black);
  void drawLine(int x1, int y1, int x2, int y2, int thickness, bool black);
  void drawText(int fontId, int x, int y, const char* text, bool black);
  void drawTextCentered(int fontId, int x, int boxY, int boxH, const char* text, bool black);
  int getTextWidth(int fontId, const char* text) const;
  int getScreenWidth() const;
  int getScreenHeight() const;
  void display();

 private:
  freeink::ui::DisplayTarget& target_;
};

}  // namespace calc
