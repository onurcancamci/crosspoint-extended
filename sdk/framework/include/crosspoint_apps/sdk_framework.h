#pragma once

// Small SDK framework fixture shipped with the app SDK build path. It exists
// so the selective framework/font-cut linker can be exercised and documented;
// the full Toybox/FreeInkUI component set is layered on the same manifest
// mechanism by later SDK work.

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cp_sdk_font_cut {
  const char* name;
  const unsigned char* bitmap;
  uint32_t size;
  uint16_t width;
  uint16_t height;
} cp_sdk_font_cut_t;

void cp_sdk_draw_status_header(int y, const char* label);
void cp_sdk_draw_unused_panel(int y);

extern const cp_sdk_font_cut_t cp_sdk_font_cut_small;
extern const cp_sdk_font_cut_t cp_sdk_font_cut_large;

#ifdef __cplusplus
}
#endif
