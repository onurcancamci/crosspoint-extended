// CrossPoint SD-card native hello-world app: a persisted tally counter.
#include <crosspoint_apps/cp_app.h>

CP_APP_METADATA("tally", "Tally", 1, CP_HOST_ABI_VERSION);

#define STATE_FILE "state"
#define STATE_MAGIC 0x54414C4Cu  // "TALL"

typedef struct persisted_state {
  uint32_t magic;
  uint32_t count;
} persisted_state_t;

static uint32_t load_count(void) {
  persisted_state_t state = {0, 0};
  const cp_file_t file = cp_storage_open(STATE_FILE, CP_STORAGE_READ);
  if (file != CP_FILE_INVALID) {
    const int32_t read = cp_storage_read(file, &state, sizeof(state));
    cp_storage_close(file);
    if (read != (int32_t)sizeof(state) || state.magic != STATE_MAGIC) return 0;
  }
  return state.count;
}

static void save_count(uint32_t count) {
  persisted_state_t state = {STATE_MAGIC, count};
  const cp_file_t file = cp_storage_open(STATE_FILE, CP_STORAGE_WRITE);
  if (file == CP_FILE_INVALID) return;
  cp_storage_write(file, &state, sizeof(state));
  cp_storage_close(file);
}

static void format_u32(uint32_t value, char* out, uint32_t outSize) {
  char digits[12];
  uint32_t count = 0;
  do {
    digits[count++] = (char)('0' + (value % 10u));
    value /= 10u;
  } while (value != 0 && count < sizeof(digits));
  uint32_t pos = 0;
  if (outSize == 0) return;
  while (count > 0 && pos + 1 < outSize) out[pos++] = digits[--count];
  out[pos] = '\0';
}

static void draw_screen(uint32_t count) {
  const int width = cp_screen_width();
  const int height = cp_screen_height();
  char number[12];
  format_u32(count, number, sizeof(number));

  cp_clear_screen(0xFF);
  cp_draw_rect(16, 16, width - 32, height - 32, 1);

  cp_draw_text_centered(CP_FONT_BODY, 56, "TALLY", 1);
  cp_draw_text_centered(CP_FONT_LARGE, height / 2 - cp_font_height(CP_FONT_LARGE), number, 1);
  cp_draw_text_centered(CP_FONT_SMALL, height - 112, "Confirm/top tap +1", 1);
  cp_draw_text_centered(CP_FONT_SMALL, height - 88, "Up/bottom tap -1", 1);
  cp_draw_text_centered(CP_FONT_SMALL, height - 64, "Down reset   Back exit", 1);
  cp_display(CP_REFRESH_FAST);
}

int cp_app_entry(void) {
  uint32_t count = load_count();
  uint32_t shown = count;
  int redraw = 1;

  while (!cp_exit_requested()) {
    if (redraw) {
      draw_screen(shown);
      redraw = 0;
    }

    cp_input_snapshot_t input = {0};
    input.struct_size = sizeof(input);
    cp_input_poll(&input);

    if (input.pressed & CP_BUTTON_BACK) {
      cp_request_exit(0);
      break;
    }

    int changed = 0;
    if (input.pressed & CP_BUTTON_CONFIRM) {
      ++count;
      changed = 1;
    }
    if (input.pressed & CP_BUTTON_UP) {
      if (count > 0) --count;
      changed = 1;
    }
    if (input.pressed & CP_BUTTON_DOWN) {
      count = 0;
      changed = 1;
    }
    if (input.touch_flags & CP_TOUCH_TAPPED) {
      if (input.touch_y < cp_screen_height() / 2) {
        ++count;
      } else if (count > 0) {
        --count;
      }
      changed = 1;
    }

    if (changed) {
      save_count(count);
      shown = count;
      redraw = 1;
    } else {
      cp_delay_ms(20);
    }
  }
  return 0;
}
