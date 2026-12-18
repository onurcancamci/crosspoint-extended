// Toybox SDK sample app: builds a Toybox screen over the app framebuffer with
// FreeInkUI's DisplayTarget and two generated BitmapFont cuts. It includes no
// firmware, Activity, GfxRenderer or EpdFont headers.
#include <FreeInkUI.h>
#include <Toybox.h>
#include <ToyboxScreen.h>
#include <ToyboxSeed.h>
#include <ToyboxTheme.h>
#include <ToyboxTokens.h>
#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/cp_app_support.h>
#include <fonts/toybox_20.h>
#include <fonts/toybox_30.h>

CP_APP_METADATA("toybox", "Toybox SDK Sample", 1, CP_HOST_ABI_VERSION);

namespace {

namespace fui = freeink::ui;

enum : fui::ActionId {
  ActionTap = 1,
};

struct Model {
  const char* title = "TOYBOX";
  const char* line = "SDK SCREEN";
  const char* button = "TAP ME";
  uint32_t seed = 0;
};

void buildScreen(toybox::Screen& screen, const Model& model) {
  fui::HeaderProps header;
  header.title = model.title;
  header.borderEdges = fui::EdgesNone;
  toybox::absoluteChrome(screen);
  toybox::headerBand(screen, header);
  screen.insetContent(fui::Insets{toybox::kGutter * 3, toybox::kMargin, toybox::kMargin, toybox::kMargin});

  fui::TextStyle body;
  body.font = fui::FONT_SLOT_BODY;
  body.align = fui::TextAlign::Center;
  const fui::Rect band = screen.takeTop(48);
  screen.target().text(fui::makeRect(band.x, band.y, band.width, toybox::kUiCut.lineHeight), model.line, body);

  toybox::rule(screen.target(), screen.device().width, band.bottom() + 6);
  (void)model.seed;

  fui::ButtonProps button;
  button.label = model.button;
  button.action = ActionTap;
  button.borderEdges = fui::EdgesNone;
  screen.button(button, screen.takeBottom(toybox::kPillHeight));
}

}  // namespace

extern "C" int cp_app_entry(void) {
  uint8_t* framebuffer = cp_framebuffer();
  const int width = cp_framebuffer_width();
  const int height = cp_framebuffer_height();
  const int stride = cp_framebuffer_stride();
  if (framebuffer == nullptr || width <= 0 || height <= 0 || stride <= 0) {
    cp_request_exit(1);
    return 1;
  }

  fui::DisplayTarget target(framebuffer, static_cast<int16_t>(width), static_cast<int16_t>(height),
                            static_cast<int16_t>(stride));
  // Only the two cuts this app references: toybox_20 for rows/body and
  // toybox_30 for the header band. No registry and no other font cuts are
  // linked into the app.
  target.setFont(fui::FONT_SLOT_SMALL, toybox::fonts::kToybox20);
  target.setFont(fui::FONT_SLOT_BODY, toybox::fonts::kToybox20);
  target.setFont(fui::FONT_SLOT_TITLE, toybox::fonts::kToybox30);
  target.fill(target.deviceContext().screen(), fui::Paint::solid(fui::Color::White));
  toybox::verifyCutMetrics(toybox::fonts::kToybox20, toybox::kUiCut, "toybox_20");
  toybox::verifyCutMetrics(toybox::fonts::kToybox30, toybox::kDisplayCut, "toybox_30");

  const Model model{};
  toybox::Interactions interactions;
  const fui::DeviceContext device = target.deviceContext();
  const fui::InputSnapshot noInput{};
  {
    toybox::Frame frame(target, device, noInput, interactions);
    toybox::Screen screen(frame);
    buildScreen(screen, model);
  }
  toybox::reportOverflow(interactions, "Toybox sample");
  cpapp::present(CP_REFRESH_FULL);

  // Touch ToyboxSeed so the SDK build selects its optional component source;
  // unused Toybox components (keyboard, icons, unused fixture panels) stay out.
  const uint32_t seed = toybox::seed();
  if (seed == 0) {
    cp_request_exit(1);
    return 1;
  }
  return 0;
}
