#include "CalcFonts.h"

#include <EpdFont.h>
#include <EpdFontFamily.h>
#include <Logging.h>

#include "fonts/calc_10_bold.h"
#include "fonts/calc_10_regular.h"
#include "fonts/calc_6_regular.h"
#include "fonts/calc_8_bold.h"
#include "fonts/calc_8_regular.h"

namespace calc {
namespace {

EpdFont font6(&calc_6_regular);
EpdFont font8(&calc_8_regular);
EpdFont font8Bold(&calc_8_bold);
EpdFont font10(&calc_10_regular);
EpdFont font10Bold(&calc_10_bold);

EpdFontFamily family6(6, &font6);
EpdFontFamily family8(8, &font8);
EpdFontFamily family8Bold(8, &font8Bold);
EpdFontFamily family10(10, &font10);
EpdFontFamily family10Bold(10, &font10Bold);

bool registered = false;

const EpdFontData* dataFor(const int fontId) {
  switch (fontId) {
    case kFont6:
      return &calc_6_regular;
    case kFont8:
      return &calc_8_regular;
    case kFont8Bold:
      return &calc_8_bold;
    case kFont10:
      return &calc_10_regular;
    case kFont10Bold:
      return &calc_10_bold;
    default:
      return &calc_10_regular;
  }
}

const EpdFontFamily& familyFor(const int fontId) {
  switch (fontId) {
    case kFont6:
      return family6;
    case kFont8:
      return family8;
    case kFont8Bold:
      return family8Bold;
    case kFont10:
      return family10;
    case kFont10Bold:
      return family10Bold;
    default:
      return family10;
  }
}

}  // namespace

void ensureFonts(GfxRenderer& renderer) {
  if (registered) return;
  renderer.insertFont(kFont6, family6);
  renderer.insertFont(kFont8, family8);
  renderer.insertFont(kFont8Bold, family8Bold);
  renderer.insertFont(kFont10, family10);
  renderer.insertFont(kFont10Bold, family10Bold);
  registered = true;
}

FontMetrics metricsFor(const int fontId) {
  const EpdFontData* data = dataFor(fontId);
  const EpdFontFamily& family = familyFor(fontId);
  FontMetrics metrics;
  metrics.lineHeight = data->advanceY;
  metrics.ascender = data->ascender;
  if (const auto glyph = family.getGlyph('H'); glyph.has_value()) {
    metrics.capTop = glyph->top;
    metrics.capHeight = glyph->height;
  }
  if (const auto glyph = family.getGlyph('0'); glyph.has_value()) {
    metrics.advanceX = fp4::toPixel(static_cast<int32_t>(glyph->advanceX));
  }
  return metrics;
}

void drawTextCentered(const GfxRenderer& renderer, const int fontId, const int x, const int boxY, const int boxH,
                      const char* text, const bool black) {
  const FontMetrics metrics = metricsFor(fontId);
  const int y = boxY + (boxH - metrics.capHeight) / 2 - metrics.ascender + metrics.capTop;
  renderer.drawText(fontId, x, y, text, black);
}

}  // namespace calc
