#pragma once

#include <FreeInkUIDisplayTarget.h>

namespace calc {

// App-ready BitmapFont cuts generated from NotoSansMono (OFL) and hosted by the
// app SDK. These ids are the DisplayTarget slots bound in bindFonts().
constexpr int kFont6 = 0;
constexpr int kFont8 = 1;
constexpr int kFont8Bold = 2;
constexpr int kFont10 = 3;
constexpr int kFont10Bold = 4;

struct FontMetrics {
  int lineHeight = 0;
  int ascender = 0;
  int capTop = 0;
  int capHeight = 0;
  int advanceX = 0;
};

void bindFonts(freeink::ui::DisplayTarget& target);
const freeink::ui::BitmapFont& fontFor(int fontId);
FontMetrics metricsFor(int fontId);

int textWidth(const freeink::ui::DrawTarget& target, int fontId, const char* text);
// Draws text with y as the top of its line box, matching the former renderer.
void drawText(freeink::ui::DrawTarget& target, int fontId, int x, int y, const char* text, bool black);
// Draws text with its cap band vertically centred in [boxY, boxY + boxH).
void drawTextCentered(freeink::ui::DrawTarget& target, int fontId, int x, int boxY, int boxH, const char* text,
                      bool black);

}  // namespace calc
