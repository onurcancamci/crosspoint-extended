#include "CalcCanvas.h"

#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/cp_app_support.h>

namespace calc {
namespace {

namespace fui = freeink::ui;

fui::Paint paintFor(const bool black) { return fui::Paint::solid(black ? fui::Color::Black : fui::Color::White); }

}  // namespace

void CalcCanvas::clearScreen() { target_.fill(target_.deviceContext().screen(), fui::Paint::solid(fui::Color::White)); }

void CalcCanvas::fillRect(const int x, const int y, const int w, const int h, const bool black) {
  if (w <= 0 || h <= 0) return;
  target_.fill(fui::makeRect(x, y, w, h), paintFor(black));
}

void CalcCanvas::drawRect(const int x, const int y, const int w, const int h, const int thickness, const bool black) {
  if (w <= 0 || h <= 0 || thickness <= 0) return;
  target_.stroke(fui::makeRect(x, y, w, h), paintFor(black), static_cast<uint8_t>(thickness));
}

void CalcCanvas::drawLine(const int x1, const int y1, const int x2, const int y2, const int thickness,
                          const bool black) {
  const fui::Paint paint = paintFor(black);
  for (int i = 0; i < thickness; ++i) {
    target_.line(fui::Point{static_cast<int16_t>(x1), static_cast<int16_t>(y1 + i)},
                 fui::Point{static_cast<int16_t>(x2), static_cast<int16_t>(y2 + i)}, 1, paint);
  }
}

void CalcCanvas::drawText(const int fontId, const int x, const int y, const char* text, const bool black) {
  calc::drawText(target_, fontId, x, y, text, black);
}

void CalcCanvas::drawTextCentered(const int fontId, const int x, const int boxY, const int boxH, const char* text,
                                  const bool black) {
  calc::drawTextCentered(target_, fontId, x, boxY, boxH, text, black);
}

int CalcCanvas::getTextWidth(const int fontId, const char* text) const {
  return calc::textWidth(target_, fontId, text);
}

int CalcCanvas::getScreenWidth() const { return target_.logicalWidth(); }

int CalcCanvas::getScreenHeight() const { return target_.logicalHeight(); }

void CalcCanvas::display() { cpapp::present(CP_REFRESH_FAST); }

}  // namespace calc
