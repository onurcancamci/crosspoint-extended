// App-side helper shims implemented only through the public cp_* host ABI.
#include <crosspoint_apps/cp_app_support.h>

#include "../framework/toybox/PaintClock.h"

namespace {

cp_app_paint_clock_t gPaintClock = {};

}  // namespace

extern "C" {

void cp_app_convert_input(const cp_input_snapshot_t* snapshot, cp_app_input_state_t* out) {
  if (out == nullptr) return;
  cp_app_input_state_t state = {};
  if (snapshot != nullptr) {
    state.pressed = snapshot->pressed;
    state.released = snapshot->released;
    state.held = snapshot->held;
    state.touch_x = snapshot->touch_x;
    state.touch_y = snapshot->touch_y;
    state.touch_flags = snapshot->touch_flags;
    state.touch_held = snapshot->touch_held;
    state.swipe_dir = snapshot->swipe_dir;
    state.swipe_start_x = snapshot->swipe_start_x;
    state.swipe_start_y = snapshot->swipe_start_y;
  }
  *out = state;
}

void cp_app_poll_input(cp_app_input_state_t* out) {
  if (out == nullptr) return;
  cp_input_snapshot_t raw = {};
  raw.struct_size = sizeof(raw);
  cp_input_poll(&raw);
  cp_app_convert_input(&raw, out);
}

void cp_app_log_message(uint32_t level, const char* tag, const char* message) { cp_log(level, tag, message); }

uint32_t cp_app_millis(void) { return cp_millis(); }
uint64_t cp_app_uptime_us(void) { return cp_uptime_us(); }

void cp_app_present(uint32_t refresh_mode) {
  cp_display(refresh_mode);
  paintclock::notePainted();
  const uint32_t now = cp_millis();
  if (gPaintClock.paint_count == 0) {
    gPaintClock.first_paint_millis = now;
  }
  gPaintClock.last_paint_millis = now;
  gPaintClock.last_refresh_mode = refresh_mode;
  ++gPaintClock.paint_count;
  gPaintClock.has_painted = 1;
}

void cp_app_paint_clock_snapshot(cp_app_paint_clock_t* out) {
  if (out == nullptr) return;
  *out = gPaintClock;
}

void cp_app_paint_clock_reset(void) { gPaintClock = cp_app_paint_clock_t{}; }

}  // extern "C"
