#include <crosspoint_apps/sdk_framework.h>

static const unsigned char kBitmap[8] = {0x3c, 0x42, 0x42, 0x7e, 0x42, 0x42, 0x42, 0x00};

const cp_sdk_font_cut_t cp_sdk_font_cut_small = {"small", kBitmap, sizeof(kBitmap), 8, 8};
