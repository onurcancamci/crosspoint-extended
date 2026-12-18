#pragma once

// The search keyboard, one implementation for every app that types into a
// field. The built-in layouts in the theme's key metrics, GO for Enter, and NO
// word on Shift: the letter pages draw the keyboard's own arrow in every theme
// and language, and the symbol pages their own "#+=" and "123", which say which
// page you are on.
//
// The keyboard registers more hit rects than a toybox screen holds, so it has a
// table of its own, which the activity routes before the screen's.
//
// App-SDK adaptation: draws through a FreeInkUI DisplayTarget over the app
// framebuffer. The caller binds the font cuts it wants on the target before
// calling drawSearchKeyboard.

#include <FreeInkUI.h>
#include <FreeInkUIDisplayTarget.h>

namespace toybox {

constexpr int kSearchKeyboardKeys = 56;
using SearchKeyboardTable = freeink::ui::InteractionBuffer<kSearchKeyboardKeys>;

// Where the keyboard sits for `layout`: 94% of the width, centred, eight pixels
// above the panel's foot.
freeink::ui::Rect searchKeyboardRect(const freeink::ui::DisplayTarget& target,
                                     const freeink::ui::KeyboardLayout& layout);

// Draws `layout` there and publishes `table`, every key reporting `keyAction`
// with the key as its value. `symbols` says which page the mode key returns to.
void drawSearchKeyboard(freeink::ui::DisplayTarget& target, const freeink::ui::KeyboardLayout& layout, bool symbols,
                        freeink::ui::ActionId keyAction, SearchKeyboardTable& table);

}  // namespace toybox
