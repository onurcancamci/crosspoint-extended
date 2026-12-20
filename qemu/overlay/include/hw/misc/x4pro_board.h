#pragma once

#include "hw/sysbus.h"
#include "chardev/char-fe.h"
#include "hw/display/epd_x4pro.h"
#include "hw/gpio/esp32_gpio.h"
#include "hw/input/gt911.h"
#include "hw/misc/x4pro_i2c.h"

#define TYPE_X4PRO_BOARD "x4pro.board"
#define X4PRO_BOARD(obj) OBJECT_CHECK(X4ProBoardState, (obj), TYPE_X4PRO_BOARD)

typedef struct X4ProBoardState {
    SysBusDevice parent_obj;
    CharBackend chr;
    Esp32GpioState *gpio;
    X4ProEpdState *epd;
    X4ProGt911State *gt911;
    X4ProRtcState *rtc;
    X4ProGaugeState *gauge;
    char line[2048];
    int line_len;
    bool usb_present;
} X4ProBoardState;

void x4pro_board_attach(X4ProBoardState *s, Esp32GpioState *gpio, X4ProEpdState *epd,
                        X4ProGt911State *gt911, X4ProRtcState *rtc, X4ProGaugeState *gauge);
