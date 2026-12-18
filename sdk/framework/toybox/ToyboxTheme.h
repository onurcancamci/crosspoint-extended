#pragma once

// The target-side half of the Toybox theme: binding real BitmapFont cuts to
// FreeInkUI's font slots, and the one place that notices an overflowing
// interaction table. The tokens themselves are freestanding, in ToyboxTokens.h.
//
// App-SDK adaptation: targets are FreeInkUI DisplayTargets over the app
// framebuffer, not the firmware's GfxRendererTarget. The face presets are
// inline and reference the per-cut extern symbols, so calling one links only
// the cuts that preset names; an app that binds fonts itself links only its own.

#include <FreeInkUIDisplayTarget.h>
#include <crosspoint_apps/cp_app_support.h>

#include <cstdio>

#include "ToyboxFonts.h"
#include "ToyboxScreen.h"
#include "ToyboxTokens.h"

namespace toybox {

namespace fui = freeink::ui;

// Which typefaces a screen speaks in.
//
// Toybox is the shapes -- the black header band, the pill buttons, the hairline
// rows, the proportions -- and those stay shared so the apps read as one system.
// The faces do not: a game gets its own, so you can tell what you are playing
// from across the room without reading a word.
//
// FreeInkUI's theme uses three working slots: `small` is the dense cut for
// tiles and buttons, `body` is rows and labels, `title` is the header band.
// Rebinding a slot costs one assignment, so a screen may use more cuts than the
// three slots it started with.
struct Faces {
  const fui::BitmapFont* small = nullptr;
  const fui::BitmapFont* body = nullptr;
  const fui::BitmapFont* title = nullptr;
};

// Jersey throughout: the fork's default, used by the Games menu and Chess.
inline Faces toyboxFaces() {
  return Faces{&fonts::cp_sdk_font_toybox_10, &fonts::cp_sdk_font_toybox_20, &fonts::cp_sdk_font_toybox_30};
}

// Connections speaks Instrument Serif -- chosen because it is the only elegant
// face also condensed enough to set a long word inside a square tile.
inline Faces serifBoardFaces() {
  return Faces{&fonts::cp_sdk_font_instrument_13, &fonts::cp_sdk_font_toybox_20, &fonts::cp_sdk_font_toybox_30};
}
inline Faces serifMenuFaces() {
  return Faces{&fonts::cp_sdk_font_instrument_10, &fonts::cp_sdk_font_instrument_13, &fonts::cp_sdk_font_toybox_30};
}

// For an app whose own surface is a page of prose.
inline Faces readingFaces() {
  return Faces{&fonts::cp_sdk_font_toybox_10, &fonts::cp_sdk_font_reading_serif_14, &fonts::cp_sdk_font_toybox_30};
}
inline Faces readingChromeFaces() {
  return Faces{&fonts::cp_sdk_font_toybox_14, &fonts::cp_sdk_font_reading_serif_14, &fonts::cp_sdk_font_toybox_30};
}
inline Faces readingAddressFaces() {
  return Faces{&fonts::cp_sdk_font_reading_serif_bold_12, &fonts::cp_sdk_font_reading_serif_14,
               &fonts::cp_sdk_font_toybox_30};
}
inline Faces pairingCodeFaces() {
  return Faces{&fonts::cp_sdk_font_toybox_64, &fonts::cp_sdk_font_reading_serif_14, &fonts::cp_sdk_font_toybox_30};
}
inline Faces readerFaces() {
  return Faces{&fonts::cp_sdk_font_reading_serif_11, &fonts::cp_sdk_font_reading_serif_14,
               &fonts::cp_sdk_font_reading_serif_bold_16};
}
inline Faces cardFaces() {
  return Faces{&fonts::cp_sdk_font_toybox_44, &fonts::cp_sdk_font_toybox_30, &fonts::cp_sdk_font_toybox_64};
}
inline Faces proseMenuFaces() {
  return Faces{&fonts::cp_sdk_font_toybox_14, &fonts::cp_sdk_font_toybox_20, &fonts::cp_sdk_font_toybox_30};
}
inline Faces bigNumberFaces() {
  return Faces{&fonts::cp_sdk_font_toybox_14, &fonts::cp_sdk_font_toybox_64, &fonts::cp_sdk_font_toybox_30};
}

// Point a DisplayTarget's three slots at the faces a screen speaks in. Null
// slots are left as the caller configured them.
inline void applyFaces(fui::DisplayTarget& target, const Faces& faces) {
  if (faces.small != nullptr) target.setFont(fui::FONT_SLOT_SMALL, *faces.small);
  if (faces.body != nullptr) target.setFont(fui::FONT_SLOT_BODY, *faces.body);
  if (faces.title != nullptr) target.setFont(fui::FONT_SLOT_TITLE, *faces.title);
}

// Overflow means a control drew but registered no hit rect, which reads to a
// user as a dead button and to a developer as nothing at all. Cheap to check
// once per paint; the alternative is finding it by tapping.
inline void reportOverflow(const Interactions& interactions, const char* screenName) {
  if (!interactions.overflowed()) return;
  char message[128];
  std::snprintf(message, sizeof(message), "%s registered more than %d interactions; some controls are not tappable",
                screenName == nullptr ? "screen" : screenName, static_cast<int>(kMaxInteractions));
  cpapp::logError("TOYBOX", message);
}

// Vertical top for an element of height h centred in the VISIBLE part of the
// header band, for drawing straight to a target. The twin of
// toybox::bandCenterY(Screen&, int16_t), and it exists so the band's height is
// named in exactly one place.
inline int bandCenterY(const fui::DeviceContext& device, const int elementH) {
  const int viewTop = device.safeArea.top;
  return viewTop + (kHeaderHeight - viewTop - elementH) / 2;
}

// The band's own rect at target coordinates: absolute chrome puts it at the
// panel's top-left corner, full width. For hit rects and decorations an app
// registers over the band itself.
inline fui::Rect headerBandRect(const fui::DeviceContext& device) {
  return fui::makeRect(0, 0, device.width, kHeaderHeight);
}

}  // namespace toybox
