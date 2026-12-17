#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/sdk_framework.h>

extern "C" void cp_sdk_draw_status_header(const int y, const char* label) {
  const int width = cp_screen_width();
  cp_draw_rect(12, y, width - 24, 28, 1);
  cp_draw_text(CP_FONT_BODY, 20, y + 6, label != nullptr ? label : "", 1);
}
