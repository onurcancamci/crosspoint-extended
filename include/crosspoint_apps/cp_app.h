#pragma once

// CrossPoint SD-card native app SDK (C ABI).
//
// Apps are relocatable 32-bit Xtensa ELF files built against this header with
// scripts/build_app.py and copied to /Apps/<name>.bin on the SD card. They link
// only against the names declared here; the firmware resolves them by name at
// launch through its generated export table. Once ABI version 1 is released,
// declarations and struct layouts are append-only; incompatible changes use a
// new cp_v2_* symbol or a new CP_HOST_ABI_VERSION.

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CP_HOST_ABI_VERSION 1u
#define CP_APP_METADATA_SECTION ".crosspoint_app"
#define CP_APP_METADATA_MAGIC 0x50415043u  // "CPAP"

typedef struct cp_app_metadata {
  uint32_t magic;
  uint16_t struct_size;
  uint16_t app_version;
  uint32_t required_abi;
  char id[32];
  char name[48];
} cp_app_metadata_t;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(cp_app_metadata_t) == 92, "app metadata layout changed");
#elif defined(__cplusplus) && __cplusplus >= 201103L
static_assert(sizeof(cp_app_metadata_t) == 92, "app metadata layout changed");
#endif

// Place this once in the app source. `id` is used as the app's state folder
// name (/.crosspoint/apps/<id>/) and may contain only [A-Za-z0-9._-].
#define CP_APP_METADATA(id_, name_, version_, abi_)                                                               \
  __attribute__((section(CP_APP_METADATA_SECTION), used, aligned(4))) const cp_app_metadata_t cp_app_metadata = { \
      CP_APP_METADATA_MAGIC, sizeof(cp_app_metadata_t), (version_), (abi_), id_, name_}

// Top-level ABI value exported as a data symbol so apps and the loader can
// inspect the running firmware's host ABI.
extern uint32_t cp_host_abi_version;

enum cp_refresh_mode {
  CP_REFRESH_FULL = 0,
  CP_REFRESH_HALF = 1,
  CP_REFRESH_FAST = 2,
};

enum cp_font {
  CP_FONT_SMALL = 0,
  CP_FONT_BODY = 1,
  CP_FONT_LARGE = 2,
};

enum cp_button_bits {
  CP_BUTTON_BACK = 1u << 0,
  CP_BUTTON_CONFIRM = 1u << 1,
  CP_BUTTON_LEFT = 1u << 2,
  CP_BUTTON_RIGHT = 1u << 3,
  CP_BUTTON_UP = 1u << 4,
  CP_BUTTON_DOWN = 1u << 5,
  CP_BUTTON_POWER = 1u << 6,
  CP_BUTTON_PAGE_BACK = 1u << 7,
  CP_BUTTON_PAGE_FORWARD = 1u << 8,
};

enum cp_touch_flags {
  CP_TOUCH_DOWN = 1u << 0,
  CP_TOUCH_TAPPED = 1u << 1,
  CP_TOUCH_RELEASED = 1u << 2,
};

typedef struct cp_input_snapshot {
  uint32_t struct_size;
  uint32_t pressed;
  uint32_t released;
  uint32_t held;
  int32_t touch_x;
  int32_t touch_y;
  uint32_t touch_flags;
  uint32_t reserved;
} cp_input_snapshot_t;

enum cp_log_level {
  CP_LOG_DEBUG = 0,
  CP_LOG_INFO = 1,
  CP_LOG_ERROR = 2,
};

// Display. Coordinates are logical screen pixels; colour is 0 for black and
// non-zero for white. The host owns refresh timing and panel state.
int cp_screen_width(void);
int cp_screen_height(void);
void cp_clear_screen(uint8_t color);
void cp_draw_pixel(int x, int y, uint8_t black);
void cp_draw_rect(int x, int y, int width, int height, uint8_t black);
void cp_fill_rect(int x, int y, int width, int height, uint8_t black);
int cp_font_height(uint32_t font);
int cp_measure_text(uint32_t font, const char* text);
void cp_draw_text(uint32_t font, int x, int y, const char* text, uint8_t black);
void cp_draw_text_centered(uint32_t font, int y, const char* text, uint8_t black);
void cp_display(uint32_t refresh_mode);

// Input. Call once per frame; `snapshot->struct_size` must be set to
// sizeof(cp_input_snapshot_t). Edge bits are valid for that frame only.
void cp_input_poll(cp_input_snapshot_t* snapshot);
void cp_delay_ms(uint32_t milliseconds);

// Time and lifecycle.
uint32_t cp_millis(void);
uint64_t cp_uptime_us(void);
void cp_request_exit(int32_t code);
int cp_exit_requested(void);

// App-owned persistent storage under /.crosspoint/apps/<app-id>/. `name` is a
// single file name with no path separators. Write handles commit atomically
// when closed; the host serialises all SD access.
typedef uint32_t cp_file_t;
#define CP_FILE_INVALID 0u

enum cp_storage_mode {
  CP_STORAGE_READ = 1,
  CP_STORAGE_WRITE = 2,
};

cp_file_t cp_storage_open(const char* name, uint32_t mode);
int32_t cp_storage_read(cp_file_t file, void* buffer, uint32_t length);
int32_t cp_storage_write(cp_file_t file, const void* buffer, uint32_t length);
int32_t cp_storage_seek(cp_file_t file, uint32_t offset);
int32_t cp_storage_size(cp_file_t file);
void cp_storage_close(cp_file_t file);
int cp_storage_delete(const char* name);

// Memory. PSRAM and internal RAM are explicit; every allocation is freed when
// the app exits even if the app forgot to release it.
void* cp_malloc_psram(uint32_t bytes);
void* cp_malloc_internal(uint32_t bytes);
void cp_free(void* pointer);

// Logging goes to the firmware serial/log ring.
void cp_log(uint32_t level, const char* tag, const char* message);

#ifdef __cplusplus
}
#endif
