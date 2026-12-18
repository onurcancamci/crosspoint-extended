#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/sdk_framework.h>

extern "C" void cp_sdk_draw_unused_panel(const int y) { cp_draw_rect(16, y, cp_screen_width() - 32, 18, 1); }
