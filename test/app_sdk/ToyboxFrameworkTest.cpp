// Host tests for the app-SDK Toybox framework. This target deliberately has
// only the FreeInkUI, Icons and sdk/framework/toybox include roots: no firmware
// lib/, src/, Activity or GfxRenderer header can be found, so a stray firmware
// dependency fails to compile rather than passing silently.

#include <FreeInkUIDisplayTarget.h>
#include <ToyboxScreen.h>
#include <ToyboxSeed.h>
#include <ToyboxTheme.h>
#include <ToyboxTokens.h>
#include <fonts/toybox_20.h>
#include <fonts/toybox_30.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

namespace fui = freeink::ui;

struct DrawCall {
  enum Kind { Fill, Stroke, Line, Triangle, Text, Bitmap } kind;
  fui::Rect rect{};
  std::string text;
  fui::Color color = fui::Color::Transparent;
};

class FakeDrawTarget final : public fui::DrawTarget {
 public:
  fui::Size measureText(const fui::FontId, const char* text, const fui::TextStyle) const override {
    const size_t len = text == nullptr ? 0 : std::strlen(text);
    return fui::Size{static_cast<int16_t>(len * 10), 42};
  }

  int16_t lineHeight(const fui::FontId font) const override {
    if (font == fui::FONT_SLOT_SMALL) return 21;
    if (font == fui::FONT_SLOT_TITLE) return 63;
    return 42;
  }

  void fill(const fui::Rect rect, const fui::Paint paint, const uint8_t = 0, const uint8_t = fui::CornersAll) override {
    calls.push_back(DrawCall{DrawCall::Fill, rect, {}, paint.color});
  }

  void stroke(const fui::Rect rect, const fui::Paint paint, const uint8_t, const uint8_t = 0,
              const uint8_t = fui::CornersAll) override {
    calls.push_back(DrawCall{DrawCall::Stroke, rect, {}, paint.color});
  }

  void line(const fui::Point, const fui::Point, const uint8_t, const fui::Paint paint) override {
    calls.push_back(DrawCall{DrawCall::Line, {}, {}, paint.color});
  }

  void triangle(const fui::Point, const fui::Point, const fui::Point, const fui::Paint paint) override {
    calls.push_back(DrawCall{DrawCall::Triangle, {}, {}, paint.color});
  }

  void text(const fui::Rect rect, const char* text, const fui::TextStyle style) override {
    calls.push_back(DrawCall{DrawCall::Text, rect, text == nullptr ? "" : text, style.color});
  }

  void bitmap(const fui::Rect rect, const fui::BitmapRef, const fui::BitmapMode, const fui::Paint foreground,
              const fui::Rotation) override {
    calls.push_back(DrawCall{DrawCall::Bitmap, rect, {}, foreground.color});
  }

  std::vector<DrawCall> calls;
};

enum : fui::ActionId {
  ActionTest = 7,
};

struct ScreenModel {
  const char* title = "TOYBOX";
  const char* label = "TAP ME";
};

void buildTestScreen(toybox::Screen& screen, const ScreenModel& model, fui::Rect& buttonRect) {
  fui::HeaderProps header;
  header.title = model.title;
  header.borderEdges = fui::EdgesNone;
  toybox::absoluteChrome(screen);
  toybox::headerBand(screen, header);
  screen.insetContent(fui::Insets{toybox::kGutter * 3, toybox::kMargin, toybox::kMargin, toybox::kMargin});

  fui::ButtonProps button;
  button.label = model.label;
  button.action = ActionTest;
  button.borderEdges = fui::EdgesNone;
  buttonRect = screen.takeBottom(toybox::kPillHeight);
  screen.button(button, buttonRect);
}

fui::DeviceContext testDevice() {
  fui::DeviceContext device;
  device.width = 480;
  device.height = 800;
  device.orientation = fui::Orientation::LandscapeCounterClockwise;
  device.touchOrientation = fui::touchOrientationFor(device.orientation);
  device.hasTouch = true;
  return device;
}

}  // namespace

TEST(ToyboxFrameworkHost, DrawsScreenAndRoutesTapsAfterPaint) {
  FakeDrawTarget target;
  const fui::DeviceContext device = testDevice();
  const fui::InputSnapshot noInput{};
  toybox::Interactions interactions;

  fui::Rect buttonRect{};
  {
    toybox::Frame frame(target, device, noInput, interactions);
    toybox::Screen screen(frame);
    buildTestScreen(screen, ScreenModel{}, buttonRect);
  }

  ASSERT_FALSE(buttonRect.empty());
  ASSERT_GT(interactions.count(), 0u);
  ASSERT_FALSE(target.calls.empty());

  bool sawTitle = false;
  bool sawButton = false;
  for (const DrawCall& call : target.calls) {
    if (call.kind == DrawCall::Text && call.text == "TOYBOX") sawTitle = true;
    if (call.kind == DrawCall::Text && call.text == "TAP ME") sawButton = true;
  }
  EXPECT_TRUE(sawTitle);
  EXPECT_TRUE(sawButton);

  // The panel paint lands after the table was built; then a release inside the
  // button's rect routes to its action.
  paintclock::notePainted();
  fui::InputSnapshot tap{};
  tap.touchReleased = true;
  tap.touchX = static_cast<int16_t>(buttonRect.x + buttonRect.width / 2);
  tap.touchY = static_cast<int16_t>(buttonRect.y + buttonRect.height / 2);
  const fui::ActionEvent event = interactions.route(tap);
  EXPECT_EQ(event.action, ActionTest);

  // A tap on a point outside every control routes to nothing.
  fui::InputSnapshot miss{};
  miss.touchReleased = true;
  miss.touchX = 1;
  miss.touchY = 1;
  EXPECT_EQ(interactions.route(miss).action, fui::NO_ACTION);
}

TEST(ToyboxFrameworkHost, GeneratedBitmapFontMatchesCutMetricsAndRendersPixels) {
  EXPECT_EQ(toybox::fonts::kToybox30.yAdvance, toybox::kDisplayCut.lineHeight);
  EXPECT_EQ(toybox::fonts::kToybox30.ascent, toybox::kDisplayCut.ascender);
  const toybox::FontMetrics metrics = toybox::metricsFor(toybox::fonts::kToybox30);
  EXPECT_EQ(metrics.capHeight, toybox::kDisplayCut.inkHeight);

  EXPECT_TRUE(toybox::fontCarries(toybox::fonts::kToybox30, 'A'));
  EXPECT_FALSE(toybox::fontCarries(toybox::fonts::kToybox30, 0x00E9));

  std::vector<uint8_t> framebuffer(480 * 800 / 8, 0xFF);
  fui::DisplayTarget target(framebuffer.data(), 480, 800, 60, fui::Orientation::LandscapeCounterClockwise);
  target.setFont(fui::FONT_SLOT_TITLE, toybox::fonts::kToybox30);
  target.fill(target.deviceContext().screen(), fui::Paint::solid(fui::Color::White));

  fui::TextStyle style;
  style.font = fui::FONT_SLOT_TITLE;
  style.color = fui::Color::Black;
  EXPECT_EQ(target.lineHeight(fui::FONT_SLOT_TITLE), toybox::kDisplayCut.lineHeight);
  EXPECT_GT(target.measureText(fui::FONT_SLOT_TITLE, "A", style).width, 0);
  target.text(fui::makeRect(20, 20, 200, toybox::kDisplayCut.lineHeight), "A", style);

  bool anyInk = false;
  for (uint8_t byte : framebuffer) {
    if (byte != 0xFF) {
      anyInk = true;
      break;
    }
  }
  EXPECT_TRUE(anyInk);
}

TEST(ToyboxFrameworkHost, ThemeTokensAndKeyPresetsAreFreestanding) {
  const fui::ThemeTokens& tokens = toybox::themeTokens();
  EXPECT_EQ(tokens.rowHeight, toybox::kRowHeight);
  EXPECT_EQ(tokens.headerHeight, toybox::kHeaderHeight);
  EXPECT_EQ(tokens.listMinRowHeight, toybox::kRowHeight);
  EXPECT_EQ(tokens.titleText.color, fui::Color::White);

  // Binding a single explicit cut must not require any other font source.
  FakeDrawTarget target;
  const toybox::Faces faces{&toybox::fonts::kToybox20, &toybox::fonts::kToybox20, &toybox::fonts::kToybox30};
  EXPECT_EQ(faces.small, &toybox::fonts::kToybox20);
  EXPECT_EQ(faces.title, &toybox::fonts::kToybox30);
}
