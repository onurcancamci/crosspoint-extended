#pragma once

// Toybox's typefaces as FreeInkUI BitmapFonts.
//
// The font cuts live in fonts/*.h (generated headers) and fonts/*.cpp (one
// source per cut so scripts/build_app.py links only the cuts an app references).
// This header only declares the cuts and provides small metric helpers; it
// never defines a registry object that pulls every cut into an app.

#include <FreeInkUI.h>
#include <FreeInkUIDisplayTarget.h>
#include <FreeInkUIFont.h>

#include <cstdint>

namespace toybox {

struct CutMetrics;

namespace fonts {

// Generated BitmapFont instances, one per cut. Declarations only: referencing
// one of these from an app causes the SDK build to select its fonts/<name>.cpp.
extern "C" const freeink::ui::BitmapFont cp_sdk_font_toybox_10;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_toybox_14;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_toybox_20;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_toybox_30;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_toybox_44;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_toybox_64;

extern "C" const freeink::ui::BitmapFont cp_sdk_font_instrument_10;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_instrument_13;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_instrument_24;

extern "C" const freeink::ui::BitmapFont cp_sdk_font_reading_serif_11;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_reading_serif_14;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_reading_serif_bold_12;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_reading_serif_bold_16;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_reading_serif_bold_18;

extern "C" const freeink::ui::BitmapFont cp_sdk_font_calc_6_regular;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_calc_8_regular;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_calc_8_bold;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_calc_10_regular;
extern "C" const freeink::ui::BitmapFont cp_sdk_font_calc_10_bold;

}  // namespace fonts

// Whether a BitmapFont carries a codepoint. BitmapFont's glyph table is
// contiguous from first..last; gaps are zero-width glyphs.
inline bool fontCarries(const freeink::ui::BitmapFont& font, const uint32_t cp) {
  if (cp < font.first || cp > font.last) return false;
  return font.glyphs[cp - font.first].xAdvance != 0 || font.glyphs[cp - font.first].height != 0;
}

// Vertical metrics of the actual ink, which is not what a line box reports.
// The component centres a line box; anything centring by eye needs the real
// numbers.
struct FontMetrics {
  int ascender = 0;   // baseline = text line top + ascender
  int capTop = 0;     // baseline up to the top of a capital
  int capHeight = 0;  // ink height of a capital
};

inline FontMetrics metricsFor(const freeink::ui::BitmapFont& font) {
  FontMetrics metrics;
  metrics.ascender = font.ascent;
  const freeink::ui::FontGlyph* glyph = nullptr;
  if (font.glyphs != nullptr && font.first <= 'H' && 'H' <= font.last) {
    glyph = &font.glyphs['H' - font.first];
  }
  if (glyph != nullptr && glyph->height > 0) {
    metrics.capTop = -glyph->yOffset;
    metrics.capHeight = glyph->height;
  }
  return metrics;
}

// Draws `text` with its capital ink vertically centred in [boxY, boxY + boxH).
// Returns the x it started at, so callers can chain. The `font` supplies the
// cut's metrics; `fontId` is the slot bound to that same cut on `target`.
inline int drawCapsCentered(freeink::ui::DrawTarget& target, const freeink::ui::FontId fontId,
                            const freeink::ui::BitmapFont& font, const int x, const int boxY, const int boxH,
                            const char* text, const bool black) {
  if (text == nullptr) return x;
  const FontMetrics metrics = metricsFor(font);
  freeink::ui::TextStyle style;
  style.font = fontId;
  style.color = black ? freeink::ui::Color::Black : freeink::ui::Color::White;
  const int16_t width = target.measureText(fontId, text, style).width;
  const int y = boxY + (boxH - metrics.capHeight) / 2 - metrics.ascender + metrics.capTop;
  target.text(freeink::ui::makeRect(x, y, width, target.lineHeight(fontId)), text, style);
  return x;
}

// Whether every reading cut carries `cp`, asked of the font data rather than a
// copied table. The caller passes the cuts it bound so this helper never pulls
// unselected cuts into an app.
inline bool readingCutsCarry(const freeink::ui::BitmapFont& reading, const freeink::ui::BitmapFont& readingBold,
                             const freeink::ui::BitmapFont& readingSmall,
                             const freeink::ui::BitmapFont& readingBoldSmall, const uint32_t cp) {
  return fontCarries(reading, cp) && fontCarries(readingBold, cp) && fontCarries(readingSmall, cp) &&
         fontCarries(readingBoldSmall, cp);
}

// Checks one cut against the metrics screens lay out with. Implemented in
// ToyboxFonts.cpp (selected only when an app calls it).
void verifyCutMetrics(const freeink::ui::BitmapFont& font, const toybox::CutMetrics& cut, const char* name);

}  // namespace toybox
