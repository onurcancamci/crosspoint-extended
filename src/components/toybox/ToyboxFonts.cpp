#include "ToyboxFonts.h"

#include <EpdFont.h>
#include <EpdFontFamily.h>
#include <Logging.h>

#include "ToyboxTokens.h"
#include "fonts/toybox_10.h"
#include "fonts/toybox_20.h"
#include "fonts/toybox_30.h"

namespace toybox {
namespace {

// Jersey 25 (SIL OFL, Google Fonts), subset and converted at 1 bit. The BW
// renderer paints any coverage above zero, so the 1-bit cuts are deliberate:
// these are pixel fonts, not antialiased ones.
EpdFont display30(&toybox_30);
EpdFont ui20(&toybox_20);
EpdFont tile10(&toybox_10);

EpdFontFamily displayFamily(30, &display30);
EpdFontFamily uiFamily(20, &ui20);
EpdFontFamily tileFamily(10, &tile10);

bool registered = false;

}  // namespace

FontMetrics metricsFor(const int fontId) {
  const EpdFontFamily& family = fontId == kDisplayFontId ? displayFamily : fontId == kTileFontId ? tileFamily : uiFamily;
  const EpdFontData* data = fontId == kDisplayFontId ? &toybox_30 : fontId == kTileFontId ? &toybox_10 : &toybox_20;
  FontMetrics metrics;
  metrics.ascender = data->ascender;
  if (const auto glyph = family.getGlyph('H'); glyph.has_value()) {
    metrics.capTop = glyph->top;
    metrics.capHeight = glyph->height;
  }
  return metrics;
}

int drawCapsCentered(const GfxRenderer& renderer, const int fontId, const int x, const int boxY, const int boxH,
                     const char* text, const bool black) {
  const FontMetrics metrics = metricsFor(fontId);
  const int y = boxY + (boxH - metrics.capHeight) / 2 - metrics.ascender + metrics.capTop;
  renderer.drawText(fontId, x, y, text, black);
  return x;
}

void verifyCutMetrics() {
  struct Pair {
    const char* name;
    const EpdFontData* data;
    const EpdFontFamily* family;
    const toybox::CutMetrics* cut;
  };
  const Pair pairs[] = {
      {"toybox_10", &toybox_10, &tileFamily, &toybox::kTileCut},
      {"toybox_20", &toybox_20, &uiFamily, &toybox::kUiCut},
      {"toybox_30", &toybox_30, &displayFamily, &toybox::kDisplayCut},
  };
  for (const Pair& pair : pairs) {
    const auto glyph = pair.family->getGlyph('H');
    const int ink = glyph.has_value() ? glyph->height : 0;
    if (pair.data->advanceY == pair.cut->lineHeight && pair.data->ascender == pair.cut->ascender &&
        ink == pair.cut->inkHeight) {
      continue;
    }
    LOG_ERR("TOYBOX", "%s moved: advanceY %d/%d ascender %d/%d ink %d/%d -- update CutMetrics in ToyboxTokens.h",
            pair.name, pair.data->advanceY, pair.cut->lineHeight, pair.data->ascender, pair.cut->ascender, ink,
            pair.cut->inkHeight);
  }
}

bool readingCutsCarry(const uint32_t cp) {
  (void)cp;
  return false;
}

void ensureFonts(GfxRenderer& renderer) {
  if (registered) return;
  verifyCutMetrics();
  renderer.insertFont(kDisplayFontId, displayFamily);
  renderer.insertFont(kUiFontId, uiFamily);
  renderer.insertFont(kTileFontId, tileFamily);
  registered = true;
}

}  // namespace toybox
