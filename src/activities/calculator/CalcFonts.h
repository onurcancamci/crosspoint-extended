#pragma once

#include <GfxRenderer.h>

namespace calc {

// Calculator-specific monospaced cuts generated from NotoSansMono (OFL).
constexpr int kFont6 = 0x70C0'0001;
constexpr int kFont8 = 0x70C0'0002;
constexpr int kFont8Bold = 0x70C0'0003;
constexpr int kFont10 = 0x70C0'0004;
constexpr int kFont10Bold = 0x70C0'0005;

struct FontMetrics {
  int lineHeight = 0;
  int ascender = 0;
  int capTop = 0;
  int capHeight = 0;
  int advanceX = 0;
};

void ensureFonts(GfxRenderer& renderer);
FontMetrics metricsFor(int fontId);

// Draws text with its cap band vertically centred in [boxY, boxY + boxH).
void drawTextCentered(const GfxRenderer& renderer, int fontId, int x, int boxY, int boxH, const char* text, bool black);

}  // namespace calc
