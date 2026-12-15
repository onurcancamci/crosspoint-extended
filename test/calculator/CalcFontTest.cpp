#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>

#include "CalcKeys.h"
#include "CalcLayout.h"
#include "EpdFontData.h"
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "fonts/calc_10_bold.h"
#include "fonts/calc_10_regular.h"
#include "fonts/calc_6_regular.h"
#include "fonts/calc_8_bold.h"
#include "fonts/calc_8_regular.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

bool glyphFor(const EpdFontData& font, const uint32_t cp, const EpdGlyph*& out) {
  for (uint32_t i = 0; i < font.intervalCount; ++i) {
    const EpdUnicodeInterval& interval = font.intervals[i];
    if (cp >= interval.first && cp <= interval.last) {
      const uint32_t index = interval.offset + (cp - interval.first);
      out = &font.glyph[index];
      return true;
    }
  }
  return false;
}

int textWidthPx(const EpdFontData& font, const char* text) {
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
    const EpdGlyph* glyph = nullptr;
    if (!glyphFor(font, cp, glyph)) return -1;
    width += fp4::toPixel(glyph->advanceX);
    pos += bytes;
    if (pos > length) return -1;
  }
  return width;
}

int capHeight(const EpdFontData& font) {
  const EpdGlyph* glyph = nullptr;
  if (!glyphFor(font, 'H', glyph)) return 0;
  return glyph->height;
}

TEST(CalcFonts, EveryKeyLabelFitsItsCell) {
  const EpdFontData* fonts[] = {&calc_10_bold, &calc_8_bold, &calc_8_regular, &calc_6_regular};
  const EpdFontData* innerFonts[] = {&calc_8_bold, &calc_8_regular, &calc_6_regular};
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
          for (const EpdFontData* font : fonts) {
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
        for (const EpdFontData* font : innerFonts) {
          const int width = textWidthPx(*font, def.label);
          if (width >= 0 && width <= tabCell.w - 6 && capHeight(*font) <= tabCell.h - 4) fits = true;
        }
        EXPECT_TRUE(fits) << "inner tab label '" << def.label << "' does not fit page " << pageIndex;
      }
    }
  }
}

TEST(CalcFonts, UnitAndParseSymbolsAreCovered) {
  const EpdFontData* fonts[] = {&calc_6_regular, &calc_8_regular, &calc_8_bold, &calc_10_regular, &calc_10_bold};
  const uint32_t required[] = {0x00AC, 0x00B0, 0x00B5, 0x00B1, 0x00D7, 0x00F7, 0x03A9, 0x03BC, 0x2032, 0x2126,
                               0x2190, 0x2192, 0x221A, 0x221E, 0x2227, 0x2228, 0x2260, 0x2264, 0x2265};
  for (const EpdFontData* font : fonts) {
    for (const uint32_t cp : required) {
      const EpdGlyph* glyph = nullptr;
      EXPECT_TRUE(glyphFor(*font, cp, glyph)) << "missing glyph U+" << std::hex << cp;
    }
  }
}

TEST(CalcFonts, GraphControlLabelsFit) {
  const EpdFontData* fonts[] = {&calc_10_bold, &calc_8_bold, &calc_8_regular, &calc_6_regular};
  const calc::CalcLayout layout = calc::makeLayout(480, 800);
  const char* labels[] = {"ZOOM \xE2\x88\x92", "ZOOM +", "WINDOW", "BACK"};
  for (int i = 0; i < 4; ++i) {
    const calc::CalcRect cell = calc::graphControlRect(layout, i + 4);
    bool fits = false;
    for (const EpdFontData* font : fonts) {
      const int width = textWidthPx(*font, labels[i]);
      if (width >= 0 && width <= cell.w - 6 && capHeight(*font) <= cell.h - 4) fits = true;
    }
    EXPECT_TRUE(fits) << labels[i];
  }
}

}  // namespace
