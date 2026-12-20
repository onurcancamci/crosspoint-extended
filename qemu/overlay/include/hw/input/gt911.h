#pragma once

#include "hw/i2c/i2c.h"

#define TYPE_X4PRO_GT911 "x4pro.gt911"
#define X4PRO_GT911(obj) OBJECT_CHECK(X4ProGt911State, (obj), TYPE_X4PRO_GT911)

typedef struct X4ProGt911State {
    I2CSlave parent_obj;
    uint16_t reg;
    int reg_bytes;
    int recv_left;
    bool touching;
    bool release_pending;
    uint16_t raw_x;
    uint16_t raw_y;
    bool home_down;
    bool home_release_pending;
} X4ProGt911State;

void x4pro_gt911_set_touch(X4ProGt911State *s, bool down, uint16_t raw_x, uint16_t raw_y);
void x4pro_gt911_set_home(X4ProGt911State *s, bool down);
