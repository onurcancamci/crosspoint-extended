// C++ SDK smoke app: exercises std::string/vector, new/delete, snprintf floats,
// libm sin/cos, FreeInkUI framework source selection, one framework component
// and one font cut.
#include <FreeInkUI.h>
#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/cp_app_support.h>
#include <crosspoint_apps/sdk_framework.h>

#include <cmath>
#include <cstdio>
#include <new>
#include <string>
#include <vector>

CP_APP_METADATA("smoke", "SDK Smoke", 1, CP_HOST_ABI_VERSION);

extern "C" int cp_app_entry(void) {
  cpapp::logInfo("SMOKE", "C++ SDK runtime smoke app");

  int* scratch = new int[4];
  for (int i = 0; i < 4; ++i) scratch[i] = i * 3;
  int sum = 0;
  for (int i = 0; i < 4; ++i) sum += scratch[i];
  delete[] scratch;

  std::vector<int> values;
  values.push_back(sum);
  values.push_back(7);
  int total = 0;
  for (size_t i = 0; i < values.size(); ++i) total += values[i];

  std::string label = "smoke";
  label += " ";
  label.append("app");

  const double wave = std::sin(0.5) + std::cos(0.5);
  char line[96];
  std::snprintf(line, sizeof(line), "%s %d %.3f", label.c_str(), total, wave);

  // Touching the default theme selects FreeInkUI's framework source without
  // pulling any all-components registry or unused font cuts.
  const freeink::ui::ThemeTokens theme = freeink::ui::defaultThemeTokens();
  const unsigned cutSeed = cp_sdk_font_cut_small.bitmap[0];

  cp_clear_screen(0xFF);
  cp_sdk_draw_status_header(static_cast<int>(theme.rowHeight % 7), line);
  cp_draw_text(CP_FONT_SMALL, 20, 64, label.c_str(), 1);
  cpapp::present(CP_REFRESH_FAST);
  cpapp::logDebug("SMOKE", line);
  cpapp::logDebug("SMOKE", cp_sdk_font_cut_small.name);
  (void)cutSeed;

  const cp_app_input_state_t state = [] {
    cp_app_input_state_t value{};
    cp_app_poll_input(&value);
    return value;
  }();
  if (state.pressed & CP_BUTTON_BACK) cp_request_exit(0);
  return 0;
}
