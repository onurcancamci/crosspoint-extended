#include "ToyboxFonts.h"

#include <crosspoint_apps/cp_app_support.h>

#include <cstdio>

#include "ToyboxTokens.h"

namespace toybox {

void verifyCutMetrics(const freeink::ui::BitmapFont& font, const CutMetrics& cut, const char* name) {
  const FontMetrics metrics = metricsFor(font);
  if (font.yAdvance == cut.lineHeight && font.ascent == cut.ascender && metrics.capHeight == cut.inkHeight) {
    return;
  }
  char message[160];
  std::snprintf(message, sizeof(message), "%s moved: yAdvance %d/%d ascent %d/%d ink %d/%d -- update CutMetrics",
                name == nullptr ? "font" : name, static_cast<int>(font.yAdvance), static_cast<int>(cut.lineHeight),
                static_cast<int>(font.ascent), static_cast<int>(cut.ascender), metrics.capHeight, cut.inkHeight);
  cpapp::logError("TOYBOX", message);
}

}  // namespace toybox
