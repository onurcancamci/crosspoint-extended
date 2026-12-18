#include "CalcFonts.h"

#include <fonts/calc_10_bold.h>
#include <fonts/calc_10_regular.h>
#include <fonts/calc_6_regular.h>
#include <fonts/calc_8_bold.h>
#include <fonts/calc_8_regular.h>

namespace calc {
namespace {

namespace fui = freeink::ui;

const fui::BitmapFont& fontForSlot(const int fontId) {
  switch (fontId) {
    case kFont6:
      return toybox::fonts::kCalc6Regular;
    case kFont8:
      return toybox::fonts::kCalc8Regular;
    case kFont8Bold:
      return toybox::fonts::kCalc8Bold;
    case kFont10:
      return toybox::fonts::kCalc10Regular;
    case kFont10Bold:
      return toybox::fonts::kCalc10Bold;
    default:
      return toybox::fonts::kCalc10Regular;
  }
}

const fui::FontGlyph* glyphFor(const fui::BitmapFont& font, const uint32_t cp) {
  if (font.glyphs == nullptr || cp < font.first || cp > font.last) return nullptr;
  return &font.glyphs[cp - font.first];
}

int spaceAdvance(const fui::BitmapFont& font) {
  if (const fui::FontGlyph* glyph = glyphFor(font, ' '); glyph != nullptr && glyph->xAdvance > 0) {
    return glyph->xAdvance;
  }
  return 8;
}

}  // namespace

void bindFonts(fui::DisplayTarget& target) {
  target.setFont(kFont6, fontForSlot(kFont6));
  target.setFont(kFont8, fontForSlot(kFont8));
  target.setFont(kFont8Bold, fontForSlot(kFont8Bold));
  target.setFont(kFont10, fontForSlot(kFont10));
  target.setFont(kFont10Bold, fontForSlot(kFont10Bold));
}

const fui::BitmapFont& fontFor(const int fontId) { return fontForSlot(fontId); }

FontMetrics metricsFor(const int fontId) {
  const fui::BitmapFont& font = fontForSlot(fontId);
  FontMetrics metrics;
  metrics.lineHeight = font.yAdvance;
  metrics.ascender = font.ascent;
  if (const fui::FontGlyph* glyph = glyphFor(font, 'H'); glyph != nullptr && glyph->height > 0) {
    metrics.capTop = -glyph->yOffset;
    metrics.capHeight = glyph->height;
  }
  if (const fui::FontGlyph* glyph = glyphFor(font, '0'); glyph != nullptr) {
    metrics.advanceX = glyph->xAdvance;
  }
  return metrics;
}

int textWidth(const fui::DrawTarget& target, const int fontId, const char* text) {
  if (text == nullptr) return 0;
  fui::TextStyle style;
  style.font = static_cast<fui::FontId>(fontId);
  style.color = fui::Color::Black;
  return target.measureText(static_cast<fui::FontId>(fontId), text, style).width;
}

void drawText(fui::DrawTarget& target, const int fontId, const int x, const int y, const char* text, const bool black) {
  if (text == nullptr || text[0] == '\0') return;
  // DisplayTarget's layout pass trims leading spaces; keep the calculator's
  // deliberate indents by shifting the pen before handing over the run.
  size_t leading = 0;
  while (text[leading] == ' ') ++leading;
  if (text[leading] == '\0') return;
  const int shift = static_cast<int>(leading) * spaceAdvance(fontForSlot(fontId));
  const char* trimmed = text + leading;
  const int width = textWidth(target, fontId, trimmed);
  if (width <= 0) return;

  fui::TextStyle style;
  style.font = static_cast<fui::FontId>(fontId);
  style.align = fui::TextAlign::Left;
  style.color = black ? fui::Color::Black : fui::Color::White;
  style.maxLines = 1;
  const int lineHeight = fontForSlot(fontId).yAdvance;
  fui::drawText(target, fui::makeRect(x + shift, y, width + 4, lineHeight), trimmed, style);
}

void drawTextCentered(fui::DrawTarget& target, const int fontId, const int x, const int boxY, const int boxH,
                      const char* text, const bool black) {
  if (text == nullptr || text[0] == '\0') return;
  const FontMetrics metrics = metricsFor(fontId);
  const int y = boxY + (boxH - metrics.capHeight) / 2 - metrics.ascender + metrics.capTop;
  drawText(target, fontId, x, y, text, black);
}

}  // namespace calc
