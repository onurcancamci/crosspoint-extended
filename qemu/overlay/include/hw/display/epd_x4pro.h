#pragma once

#include "hw/ssi/ssi.h"
#include "hw/irq.h"
#include "ui/console.h"

#define TYPE_X4PRO_EPD "x4pro.epd"
#define X4PRO_EPD(obj) OBJECT_CHECK(X4ProEpdState, (obj), TYPE_X4PRO_EPD)

#define X4PRO_PANEL_W 800
#define X4PRO_PANEL_H 480
#define X4PRO_PANEL_STRIDE 100
#define X4PRO_PLANE_BYTES (X4PRO_PANEL_W * X4PRO_PANEL_H / 8)

typedef struct Esp32GpioState Esp32GpioState;

typedef struct X4ProEpdState {
    SSIPeripheral parent_obj;

    Esp32GpioState *gpio;

    uint8_t bw[X4PRO_PLANE_BYTES];
    uint8_t red[X4PRO_PLANE_BYTES];
    uint8_t displayed[X4PRO_PANEL_W * X4PRO_PANEL_H]; /* 0,89,204,255 */
    uint8_t disp_code[X4PRO_PANEL_W * X4PRO_PANEL_H];

    uint8_t dc;
    uint8_t cs;
    uint8_t rst_n;

    uint8_t cmd;
    uint8_t data[160];
    int data_len;

    uint16_t x_start, x_end, y_start, y_end;
    uint16_t x_cur, y_cur;
    uint8_t data_entry;
    uint8_t ctrl1, ctrl2;

    uint8_t lut[112];
    int lut_len;
    int lut_kind;

    uint32_t refresh_seq;
    uint32_t last_seq;
    char last_mode[16];
    int changed_x, changed_y, changed_w, changed_h;
    bool had_update;
    QemuConsole *con;
} X4ProEpdState;

void x4pro_epd_set_gpio(X4ProEpdState *s, Esp32GpioState *gpio);
void x4pro_epd_dump(X4ProEpdState *s, const char *prefix);
const char *x4pro_epd_last_mode(const X4ProEpdState *s);
