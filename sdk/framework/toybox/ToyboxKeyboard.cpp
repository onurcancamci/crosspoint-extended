#include "ToyboxKeyboard.h"

namespace fui = freeink::ui;

namespace toybox {

namespace {

// FreeInkUI keyboard metrics matching CrossPlay's base theme.
constexpr int kKeyboardKeyHeight = 56;
constexpr int kKeyboardKeySpacing = 0;
constexpr int kKeyboardWidthPercent = 94;

}  // namespace

fui::Rect searchKeyboardRect(const fui::DisplayTarget& target, const fui::KeyboardLayout& layout) {
  const int pageWidth = target.logicalWidth();
  const int pageHeight = target.logicalHeight();
  const int rows = layout.rowCount;
  const int gap = kKeyboardKeySpacing;
  const int height = rows * kKeyboardKeyHeight + (rows > 1 ? (rows - 1) * gap : 0);
  const int width = pageWidth * kKeyboardWidthPercent / 100;
  return fui::makeRect((pageWidth - width) / 2, pageHeight - 8 - height, width, height);
}

void drawSearchKeyboard(fui::DisplayTarget& target, const fui::KeyboardLayout& layout, const bool symbols,
                        const fui::ActionId keyAction, SearchKeyboardTable& table) {
  const fui::DeviceContext device = target.deviceContext();
  table.beginPublishCycle();
  const fui::InputSnapshot noInput{};
  fui::Frame<kSearchKeyboardKeys> frame(target, device, noInput, table);

  fui::KeyboardProps props;
  props.layout = &layout;
  props.keyAction = keyAction;
  props.okLabel = "GO";
  props.modeLabel = symbols ? "abc" : "?123";
  props.inputMask = static_cast<uint16_t>(fui::InputTouch);
  props.selectedIndex = -1;
  props.labelText.font = fui::FONT_SLOT_BODY;
  props.altText.font = fui::FONT_SLOT_SMALL;
  props.gap = static_cast<int16_t>(kKeyboardKeySpacing);
  props.padding = fui::Insets{0, 0, 0, 0};
  const fui::Rect kb = searchKeyboardRect(target, layout);
  props.bottomHitOverflow = static_cast<int16_t>(device.height - kb.bottom());
  fui::keyboard(frame, kb, props);
  table.publish();
}

}  // namespace toybox
