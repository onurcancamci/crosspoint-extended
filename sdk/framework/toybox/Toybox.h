#pragma once

// Toybox: the visual language for this fork's apps.
//
// Descended from Playdate, adapted for a screen that holds still. See
// docs/design-language.md for the reasoning; this header is the vocabulary.
//
// The one rule everything else follows:
//
//   THE BLACK YOU CAN AFFORD IS INVERSELY PROPORTIONAL TO HOW OFTEN IT CHANGES.
//
// A solid black header that never repaints costs nothing: e-ink holds it at
// zero power and it never ghosts. The same amount of black in a play area that
// repaints every move ghosts badly and slows the refresh. So: solid fills for
// static chrome, dither and heavy outlines for anything that moves. That is
// what lets this look loud without behaving badly.
//
// App-SDK adaptation: the drawing helpers take FreeInkUI's DrawTarget/DisplayTarget
// instead of the firmware's GfxRenderer. Nothing here depends on firmware
// headers or the Activity layer.

#include <FreeInkUI.h>
#include <FreeInkUIDisplayTarget.h>

#include <algorithm>
#include <cstdint>

#include "ToyboxMetrics.h"

namespace toybox {

namespace fui = freeink::ui;
using Rect = fui::Rect;

// A full-width horizontal rule. Heavy by default: hairlines read as timid here.
inline void rule(fui::DrawTarget& target, const int screenWidth, const int y, const int weight = kRule) {
  target.fill(fui::makeRect(kMargin, y, screenWidth - 2 * kMargin, weight), fui::Paint::solid(fui::Color::Black));
}

inline void rule(fui::DisplayTarget& target, const int y, const int weight = kRule) {
  rule(target, target.logicalWidth(), y, weight);
}

// A gear, drawn rather than stored: at this size it is a ring with eight teeth,
// and a procedural one scales with the chrome without another asset to keep in
// step with the piece set.
inline void gear(fui::DrawTarget& target, const Rect& box, const bool ink) {
  const int cx = box.x + box.width / 2;
  const int cy = box.y + box.height / 2;
  const int outer = box.width / 2;
  const int tooth = std::max(3, outer / 3);
  const int body = outer - tooth / 2;
  const fui::Paint paint = fui::Paint::solid(ink ? fui::Color::Black : fui::Color::White);

  // Teeth first, so the body's edge cleans up where they meet it.
  for (int i = 0; i < 8; ++i) {
    static constexpr int kDx[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static constexpr int kDy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    // Diagonal teeth sit closer in, so all eight land on the same circle.
    const int reach = (kDx[i] != 0 && kDy[i] != 0) ? (body * 7) / 10 : body;
    const int tx = cx + kDx[i] * reach - tooth / 2;
    const int ty = cy + kDy[i] * reach - tooth / 2;
    target.fill(fui::makeRect(tx, ty, tooth, tooth), paint, 1);
  }
  target.fill(fui::makeRect(cx - body, cy - body, body * 2, body * 2), paint, body);
  const int hole = std::max(2, body / 2);
  target.fill(fui::makeRect(cx - hole, cy - hole, hole * 2, hole * 2),
              fui::Paint::solid(ink ? fui::Color::White : fui::Color::Black), hole);
}

// Four corner marks inside a rect. Used to flag a square without covering what
// is standing on it, and it rhymes with the brackets around the board.
inline void cornerMarks(fui::DrawTarget& target, const Rect& box, const int arm, const int weight) {
  const int x = box.x;
  const int y = box.y;
  const int w = box.width;
  const int h = box.height;
  const fui::Paint paint = fui::Paint::solid(fui::Color::Black);
  target.fill(fui::makeRect(x, y, arm, weight), paint);
  target.fill(fui::makeRect(x, y, weight, arm), paint);
  target.fill(fui::makeRect(x + w - arm, y, arm, weight), paint);
  target.fill(fui::makeRect(x + w - weight, y, weight, arm), paint);
  target.fill(fui::makeRect(x, y + h - weight, arm, weight), paint);
  target.fill(fui::makeRect(x, y + h - arm, weight, arm), paint);
  target.fill(fui::makeRect(x + w - arm, y + h - weight, arm, weight), paint);
  target.fill(fui::makeRect(x + w - weight, y + h - arm, weight, arm), paint);
}

// Blits a 1bpp bitmap, MSB first, row-major, bit set = ink. Our own asset
// format (see tools_local/chess/gen_chess_pieces.py).
// `turned` draws the sprite rotated 180 degrees, for artwork that has to read
// right to somebody sitting on the other side of the device. A rotation rather
// than a second asset: at 1 bit there is nothing to resample, so reading the
// same bits from the far corner is exact.
inline void blit1bpp(fui::DrawTarget& target, const uint8_t* bitmap, const int size, const int x, const int y,
                     const bool ink = true, const bool turned = false) {
  const int rowBytes = (size + 7) / 8;
  const fui::Paint paint = fui::Paint::solid(ink ? fui::Color::Black : fui::Color::White);
  for (int row = 0; row < size; ++row) {
    for (int col = 0; col < size; ++col) {
      if ((bitmap[row * rowBytes + (col >> 3)] >> (7 - (col & 7))) & 1) {
        const int px = turned ? size - 1 - col : col;
        const int py = turned ? size - 1 - row : row;
        target.fill(fui::makeRect(x + px, y + py, 1, 1), paint);
      }
    }
  }
}

}  // namespace toybox
