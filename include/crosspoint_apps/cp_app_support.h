#pragma once

// App-side helper shims over the host ABI: logging, time, input snapshot
// conversion and display present/paint-clock tracking. They are freestanding
// (implemented in sdk/runtime/cp_app_support.cpp) and only call exported cp_*
// host symbols.

#include <crosspoint_apps/cp_app.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cp_app_input_state {
  uint32_t pressed;
  uint32_t released;
  uint32_t held;
  int32_t touch_x;
  int32_t touch_y;
  uint32_t touch_flags;
  uint32_t touch_held;
  uint32_t swipe_dir;
  int32_t swipe_start_x;
  int32_t swipe_start_y;
} cp_app_input_state_t;

typedef struct cp_app_paint_clock {
  uint32_t paint_count;
  uint32_t first_paint_millis;
  uint32_t last_paint_millis;
  uint32_t last_refresh_mode;
  int32_t has_painted;
  uint32_t reserved;
} cp_app_paint_clock_t;

// Converts a raw host snapshot into the app-side state. Polls the host,
// initialises struct_size for the caller and converts the result.
void cp_app_convert_input(const cp_input_snapshot_t* snapshot, cp_app_input_state_t* out);
void cp_app_poll_input(cp_app_input_state_t* out);

// Thin wrappers around cp_log / cp_millis / cp_uptime_us.
void cp_app_log_message(uint32_t level, const char* tag, const char* message);
uint32_t cp_app_millis(void);
uint64_t cp_app_uptime_us(void);

// Presents the framebuffer through cp_display and timestamps the paint in the
// app-side paint clock using cp_millis(); reset clears the clock back to zero.
void cp_app_present(uint32_t refresh_mode);
void cp_app_paint_clock_snapshot(cp_app_paint_clock_t* out);
void cp_app_paint_clock_reset(void);

#ifdef __cplusplus
}

namespace cpapp {

struct InputState {
  uint32_t pressed = 0;
  uint32_t released = 0;
  uint32_t held = 0;
  int32_t touchX = 0;
  int32_t touchY = 0;
  uint32_t touchFlags = 0;
  uint32_t touchHeld = 0;
  uint32_t swipeDir = CP_SWIPE_NONE;
  int32_t swipeStartX = 0;
  int32_t swipeStartY = 0;

  bool wasPressed(uint32_t mask) const { return (pressed & mask) != 0; }
  bool wasReleased(uint32_t mask) const { return (released & mask) != 0; }
  bool isHeld(uint32_t mask) const { return (held & mask) != 0; }
  bool isTouched() const { return touchHeld != 0; }
  bool wasTapped() const { return (touchFlags & CP_TOUCH_TAPPED) != 0; }
};

inline InputState convertInput(const cp_input_snapshot_t& snapshot) {
  cp_app_input_state_t converted{};
  cp_app_convert_input(&snapshot, &converted);
  InputState state;
  state.pressed = converted.pressed;
  state.released = converted.released;
  state.held = converted.held;
  state.touchX = converted.touch_x;
  state.touchY = converted.touch_y;
  state.touchFlags = converted.touch_flags;
  state.touchHeld = converted.touch_held;
  state.swipeDir = converted.swipe_dir;
  state.swipeStartX = converted.swipe_start_x;
  state.swipeStartY = converted.swipe_start_y;
  return state;
}

inline InputState pollInput() {
  cp_app_input_state_t converted{};
  cp_app_poll_input(&converted);
  InputState state;
  state.pressed = converted.pressed;
  state.released = converted.released;
  state.held = converted.held;
  state.touchX = converted.touch_x;
  state.touchY = converted.touch_y;
  state.touchFlags = converted.touch_flags;
  state.touchHeld = converted.touch_held;
  state.swipeDir = converted.swipe_dir;
  state.swipeStartX = converted.swipe_start_x;
  state.swipeStartY = converted.swipe_start_y;
  return state;
}

inline void log(uint32_t level, const char* tag, const char* message) { cp_app_log_message(level, tag, message); }
inline void logDebug(const char* tag, const char* message) { log(CP_LOG_DEBUG, tag, message); }
inline void logInfo(const char* tag, const char* message) { log(CP_LOG_INFO, tag, message); }
inline void logError(const char* tag, const char* message) { log(CP_LOG_ERROR, tag, message); }

inline uint32_t millis() { return cp_app_millis(); }
inline uint64_t uptimeUs() { return cp_app_uptime_us(); }

struct PaintClock {
  uint32_t paintCount = 0;
  uint32_t firstPaintMillis = 0;
  uint32_t lastPaintMillis = 0;
  uint32_t lastRefreshMode = 0;
  bool hasPainted = false;
};

inline PaintClock paintClock() {
  cp_app_paint_clock_t snapshot{};
  cp_app_paint_clock_snapshot(&snapshot);
  PaintClock result{};
  result.paintCount = snapshot.paint_count;
  result.firstPaintMillis = snapshot.first_paint_millis;
  result.lastPaintMillis = snapshot.last_paint_millis;
  result.lastRefreshMode = snapshot.last_refresh_mode;
  result.hasPainted = snapshot.has_painted != 0;
  return result;
}

inline void resetPaintClock() { cp_app_paint_clock_reset(); }
inline void present(uint32_t refreshMode) { cp_app_present(refreshMode); }
inline void presentFull() { present(CP_REFRESH_FULL); }
inline void presentHalf() { present(CP_REFRESH_HALF); }
inline void presentFast() { present(CP_REFRESH_FAST); }

inline uint32_t millisSinceLastPaint() {
  const PaintClock clock = paintClock();
  if (!clock.hasPainted) return 0;
  return cp_app_millis() - clock.lastPaintMillis;
}

}  // namespace cpapp
#endif
