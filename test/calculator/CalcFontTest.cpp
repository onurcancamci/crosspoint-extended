#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>

#include "CalcFonts.h"
#include "CalcKeys.h"
#include "CalcLayout.h"

namespace {

const freeink::ui::FontGlyph* glyphFor(const freeink::ui::BitmapFont& font, const uint32_t cp) {
  if (font.glyphs == nullptr || cp < font.first || cp > font.last) return nullptr;
  return &font.glyphs[cp - font.first];
}

bool carriesGlyph(const freeink::ui::BitmapFont& font, const uint32_t cp) {
  const freeink::ui::FontGlyph* glyph = glyphFor(font, cp);
  return glyph != nullptr && (glyph->xAdvance != 0 || glyph->height != 0);
}

int textWidthPx(const freeink::ui::BitmapFont& font, const char* text) {
  if (text == nullptr) return -1;
  const int length = static_cast<int>(std::strlen(text));
  int pos = 0;
  int width = 0;
  while (pos < length) {
    const unsigned char first = static_cast<unsigned char>(text[pos]);
    int bytes = 1;
    uint32_t cp = first;
    if ((first & 0xE0) == 0xC0) {
      bytes = 2;
      cp = ((first & 0x1F) << 6) | (static_cast<unsigned char>(text[pos + 1]) & 0x3F);
    } else if ((first & 0xF0) == 0xE0) {
      bytes = 3;
      cp = ((first & 0x0F) << 12) | ((static_cast<unsigned char>(text[pos + 1]) & 0x3F) << 6) |
           (static_cast<unsigned char>(text[pos + 2]) & 0x3F);
    }
    if (!carriesGlyph(font, cp)) return -1;
    width += glyphFor(font, cp)->xAdvance;
    pos += bytes;
    if (pos > length) return -1;
  }
  return width;
}

int capHeight(const freeink::ui::BitmapFont& font) {
  const freeink::ui::FontGlyph* glyph = glyphFor(font, 'H');
  return glyph != nullptr ? glyph->height : 0;
}

}  // namespace

TEST(CalcFonts, EveryKeyLabelFitsItsCell) {
  const freeink::ui::BitmapFont* fonts[] = {&calc::fontFor(calc::kFont10Bold), &calc::fontFor(calc::kFont8Bold),
                                            &calc::fontFor(calc::kFont8), &calc::fontFor(calc::kFont6)};
  const freeink::ui::BitmapFont* innerFonts[] = {&calc::fontFor(calc::kFont8Bold), &calc::fontFor(calc::kFont8),
                                                 &calc::fontFor(calc::kFont6)};
  const calc::CalcLayout layout = calc::makeLayout(480, 800);
  for (int pageIndex = 0; pageIndex < static_cast<int>(calc::CalcPage::Count); ++pageIndex) {
    const calc::CalcPage page = static_cast<calc::CalcPage>(pageIndex);
    const calc::KeyTab& tab = calc::keyTab(page);
    for (int inner = 0; inner < static_cast<int>(tab.count); ++inner) {
      const calc::KeyGroup& def = tab.groups[inner];
      const int count = calc::keyCount(def);
      for (int i = 0; i < count; ++i) {
        const calc::KeyDef& key = def.keys[i];
        const calc::CalcRect cell = calc::keyRect(layout, page, inner, i);
        const char* labels[4] = {key.label, nullptr, nullptr, nullptr};
        int labelCount = 1;
        if (key.action == calc::KeyAction::CycleAngle) {
          labels[0] = "ANGLE: DEG";
          labels[1] = "ANGLE: RAD";
          labels[2] = "ANGLE: GRAD";
          labelCount = 3;
        }
        for (int l = 0; l < labelCount; ++l) {
          bool fits = false;
          for (const freeink::ui::BitmapFont* font : fonts) {
            const int width = textWidthPx(*font, labels[l]);
            if (width >= 0 && width <= cell.w - 6 && capHeight(*font) <= cell.h - 4) {
              fits = true;
              break;
            }
          }
          EXPECT_TRUE(fits) << "label '" << labels[l] << "' does not fit key " << i << " on page " << pageIndex
                            << " inner " << inner << " (cell " << cell.w << "x" << cell.h << ")";
        }
      }
      if (tab.count > 1) {
        const calc::CalcRect tabCell = calc::innerTabRect(layout, static_cast<int>(tab.count), inner);
        bool fits = false;
        for (const freeink::ui::BitmapFont* font : innerFonts) {
          const int width = textWidthPx(*font, def.label);
          if (width >= 0 && width <= tabCell.w - 6 && capHeight(*font) <= tabCell.h - 4) fits = true;
        }
        EXPECT_TRUE(fits) << "inner tab label '" << def.label << "' does not fit page " << pageIndex;
      }
    }
  }
}

TEST(CalcFonts, UnitAndParseSymbolsAreCovered) {
  const freeink::ui::BitmapFont* fonts[] = {&calc::fontFor(calc::kFont6), &calc::fontFor(calc::kFont8),
                                            &calc::fontFor(calc::kFont8Bold), &calc::fontFor(calc::kFont10),
                                            &calc::fontFor(calc::kFont10Bold)};
  const uint32_t required[] = {0x00AC, 0x00B0, 0x00B5, 0x00B1, 0x00D7, 0x00F7, 0x03A9, 0x03BC, 0x2032, 0x2126,
                               0x2190, 0x2192, 0x221A, 0x221E, 0x2227, 0x2228, 0x2260, 0x2264, 0x2265};
  for (const freeink::ui::BitmapFont* font : fonts) {
    for (const uint32_t cp : required) {
      EXPECT_TRUE(carriesGlyph(*font, cp)) << "missing glyph U+" << std::hex << cp;
    }
  }
}

TEST(CalcFonts, GraphControlLabelsFit) {
  const freeink::ui::BitmapFont* fonts[] = {&calc::fontFor(calc::kFont10Bold), &calc::fontFor(calc::kFont8Bold),
                                            &calc::fontFor(calc::kFont8), &calc::fontFor(calc::kFont6)};
  const calc::CalcLayout layout = calc::makeLayout(480, 800);
  const char* labels[] = {"ZOOM \xE2\x88\x92", "ZOOM +", "WINDOW", "BACK"};
  for (int i = 0; i < 4; ++i) {
    const calc::CalcRect cell = calc::graphControlRect(layout, i + 4);
    bool fits = false;
    for (const freeink::ui::BitmapFont* font : fonts) {
      const int width = textWidthPx(*font, labels[i]);
      if (width >= 0 && width <= cell.w - 6 && capHeight(*font) <= cell.h - 4) fits = true;
    }
    EXPECT_TRUE(fits) << labels[i];
  }
}

TEST(CalcFonts, MetricsMatchAppReadyCuts) {
  EXPECT_EQ(calc::metricsFor(calc::kFont6).lineHeight, 17);
  EXPECT_EQ(calc::metricsFor(calc::kFont8).lineHeight, 23);
  EXPECT_EQ(calc::metricsFor(calc::kFont8Bold).lineHeight, 23);
  EXPECT_EQ(calc::metricsFor(calc::kFont10).lineHeight, 28);
  EXPECT_EQ(calc::metricsFor(calc::kFont10Bold).lineHeight, 28);
  EXPECT_GT(calc::metricsFor(calc::kFont10).advanceX, 0);
}
