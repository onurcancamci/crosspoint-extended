/*
 * Xteink X4 Pro e-paper controller (SSD1677) protocol model.
 *
 * Models the SPI command/data protocol, RAM planes, RAM windows/partial
 * updates and the logical 4-level panel image. Waveform timing is not
 * modelled: a master activation completes synchronously (BUSY stays idle).
 */
#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qapi/error.h"
#include "hw/display/epd_x4pro.h"
#include "hw/gpio/esp32_gpio.h"
#include "ui/console.h"

enum {
    LUT_NONE = 0,
    LUT_OVERLAY,
    LUT_ABSOLUTE,
    LUT_TEXT,
    LUT_TURN,
};

static void epd_set_busy(X4ProEpdState *s, int busy)
{
    if (s->gpio) {
        esp32_gpio_set_ext_input(s->gpio, 6, busy ? 1 : 0);
    }
}

static inline int plane_bit(const uint8_t *plane, int x, int y)
{
    if (x < 0 || x >= X4PRO_PANEL_W || y < 0 || y >= X4PRO_PANEL_H) {
        return 0;
    }
    return (plane[y * X4PRO_PANEL_STRIDE + (x >> 3)] >> (7 - (x & 7))) & 1;
}

static inline void plane_set(uint8_t *plane, int x, int y, int bit)
{
    if (x < 0 || x >= X4PRO_PANEL_W || y < 0 || y >= X4PRO_PANEL_H) {
        return;
    }
    uint8_t *p = &plane[y * X4PRO_PANEL_STRIDE + (x >> 3)];
    uint8_t mask = 0x80 >> (x & 7);
    if (bit) {
        *p |= mask;
    } else {
        *p &= ~mask;
    }
}

static void epd_reset_state(X4ProEpdState *s, bool clear_ram)
{
    s->dc = 1;
    s->cs = 1;
    s->cmd = 0;
    s->data_len = 0;
    s->x_start = 0;
    s->x_end = X4PRO_PANEL_W - 1;
    s->y_start = 0;
    s->y_end = X4PRO_PANEL_H - 1;
    s->x_cur = 0;
    s->y_cur = 0;
    s->data_entry = 0x01;
    s->ctrl1 = 0;
    s->ctrl2 = 0;
    s->lut_len = 0;
    s->lut_kind = LUT_NONE;
    if (clear_ram) {
        memset(s->bw, 0xff, sizeof(s->bw));
        memset(s->red, 0xff, sizeof(s->red));
    }
}

static void epd_write_byte(X4ProEpdState *s, uint8_t value)
{
    uint8_t cmd = s->cmd;
    if (cmd == 0x24 || cmd == 0x26) {
        uint8_t *plane = cmd == 0x24 ? s->bw : s->red;
        for (int bit = 0; bit < 8; bit++) {
            plane_set(plane, s->x_cur + bit, s->y_cur, (value >> (7 - bit)) & 1);
        }
        s->x_cur += 8;
        if (s->x_cur > s->x_end) {
            s->x_cur = s->x_start;
            int inc_y = (s->data_entry & 0x02) != 0;
            if (inc_y) {
                s->y_cur++;
                if (s->y_cur > s->y_end) {
                    s->y_cur = s->y_start;
                }
            } else {
                if (s->y_cur == 0) {
                    s->y_cur = s->y_end;
                } else {
                    s->y_cur--;
                }
            }
        }
        return;
    }

    if (cmd == 0x32) {
        if (s->lut_len < (int)sizeof(s->lut)) {
            s->lut[s->lut_len++] = value;
        }
        if (s->lut_len >= 10) {
            if (s->lut[0] == 0x00 && s->lut[1] == 0x4a && s->lut[2] == 0x88) {
                s->lut_kind = LUT_ABSOLUTE;
            } else if (s->lut[0] == 0x00 && s->lut[1] == 0x00 && s->lut[2] == 0x00 &&
                       s->lut[10] == 0x54 && s->lut[11] == 0x54) {
                s->lut_kind = LUT_OVERLAY;
            } else if (s->lut[0] == 0x15 || s->lut[0] == 0x33) {
                s->lut_kind = LUT_TEXT;
            } else if (s->lut_len == 10) {
                s->lut_kind = LUT_TURN;
            }
        }
        return;
    }

    if (cmd == 0x44 || cmd == 0x45) {
        if (s->data_len < (int)sizeof(s->data)) {
            s->data[s->data_len++] = value;
        }
        if (s->data_len == 4) {
            uint16_t a = s->data[0] | (s->data[1] << 8);
            uint16_t b = s->data[2] | (s->data[3] << 8);
            if (cmd == 0x44) {
                s->x_start = a;
                s->x_end = b;
                s->x_cur = a;
            } else {
                s->y_start = a;
                s->y_end = b;
                s->y_cur = a;
            }
            s->data_len = 0;
        }
        return;
    }
    if (cmd == 0x4e || cmd == 0x4f) {
        if (s->data_len < (int)sizeof(s->data)) {
            s->data[s->data_len++] = value;
        }
        if (s->data_len == 2) {
            uint16_t v = s->data[0] | (s->data[1] << 8);
            if (cmd == 0x4e) {
                s->x_cur = v;
            } else {
                s->y_cur = v;
            }
            s->data_len = 0;
        }
        return;
    }
    if (cmd == 0x11) {
        s->data_entry = value;
    } else if (cmd == 0x21) {
        s->ctrl1 = value;
    } else if (cmd == 0x22) {
        s->ctrl2 = value;
    }
}

static uint8_t epd_compose_pixel(X4ProEpdState *s, int x, int y, int *code_out)
{
    int ry = X4PRO_PANEL_H - 1 - y;
    int bw = plane_bit(s->bw, x, ry);
    int red = plane_bit(s->red, x, ry);
    int code = (bw << 1) | red;
    int idx = y * X4PRO_PANEL_W + x;
    uint8_t out;

    if (s->last_seq == 0 && s->refresh_seq == 0) {
        /* initial white */
    }
    bool gray_activation = ((s->ctrl2 & ~0x03) == 0xcc);
    if (gray_activation) {
        if (s->lut_kind == LUT_ABSOLUTE) {
            static const uint8_t map[4] = {255, 89, 204, 0};
            out = map[code];
        } else if (s->lut_kind == LUT_OVERLAY) {
            if (code == 0) {
                out = s->displayed[idx];
            } else if (code == 1) {
                out = 204;
            } else if (code == 2) {
                out = 89;
            } else {
                out = 89;
            }
        } else if (s->lut_kind == LUT_TEXT) {
            if (code == 0) {
                out = 0;
            } else if (code == 1) {
                out = 89;
            } else if (code == 2) {
                out = 204;
            } else {
                out = 255;
            }
        } else if (s->lut_kind == LUT_TURN) {
            if (bw) {
                out = 255;
            } else if (red) {
                out = 0;
            } else {
                out = s->displayed[idx];
            }
        } else {
            out = bw ? 255 : 0;
        }
    } else if (s->lut_kind == LUT_TURN && code != 0) {
        if (bw) {
            out = 255;
        } else if (red) {
            out = 0;
        } else {
            out = s->displayed[idx];
        }
    } else {
        out = bw ? 255 : 0;
    }
    if (code_out) {
        *code_out = code;
    }
    return out;
}

static void epd_gfx_update(void *opaque)
{
    X4ProEpdState *s = opaque;
    if (!s->con) {
        return;
    }
    DisplaySurface *surface = qemu_console_surface(s->con);
    if (!surface) {
        return;
    }
    const int stride = surface_stride(surface);
    const int bpp = surface_bits_per_pixel(surface);
    uint8_t *dst = surface_data(surface);

    for (int y = 0; y < X4PRO_PANEL_H; y++) {
        uint8_t *row = dst + y * stride;
        const uint8_t *src = &s->displayed[y * X4PRO_PANEL_W];
        if (bpp == 32) {
            uint32_t *out = (uint32_t *)row;
            for (int x = 0; x < X4PRO_PANEL_W; x++) {
                uint32_t g = src[x];
                out[x] = (g << 16) | (g << 8) | g;
            }
        } else if (bpp == 16) {
            uint16_t *out = (uint16_t *)row;
            for (int x = 0; x < X4PRO_PANEL_W; x++) {
                uint32_t g = src[x];
                uint32_t r = (g * 31 + 127) / 255;
                uint32_t gg = (g * 63 + 127) / 255;
                uint32_t b = (g * 31 + 127) / 255;
                out[x] = (uint16_t)((r << 11) | (gg << 5) | b);
            }
        } else {
            break;
        }
    }
}

static void epd_gfx_invalidate(void *opaque)
{
    epd_gfx_update(opaque);
}

static const GraphicHwOps epd_gfx_ops = {
    .gfx_update = epd_gfx_update,
    .invalidate = epd_gfx_invalidate,
};

static void epd_refresh(X4ProEpdState *s)
{
    int xs = MIN(s->x_start, s->x_end);
    int xe = MAX(s->x_start, s->x_end);
    int ys = MIN(s->y_start, s->y_end);
    int ye = MAX(s->y_start, s->y_end);
    int px0 = xs;
    int px1 = xe + 1;
    int py0 = X4PRO_PANEL_H - 1 - ye;
    int py1 = X4PRO_PANEL_H - ys;

    if (px0 < 0) px0 = 0;
    if (px1 > X4PRO_PANEL_W) px1 = X4PRO_PANEL_W;
    if (py0 < 0) py0 = 0;
    if (py1 > X4PRO_PANEL_H) py1 = X4PRO_PANEL_H;
    if (px1 <= px0 || py1 <= py0) {
        px0 = 0; px1 = X4PRO_PANEL_W;
        py0 = 0; py1 = X4PRO_PANEL_H;
    }

    int minx = X4PRO_PANEL_W, miny = X4PRO_PANEL_H, maxx = -1, maxy = -1;
    bool gray_activation = ((s->ctrl2 & ~0x03) == 0xcc);
    for (int y = py0; y < py1; y++) {
        for (int x = px0; x < px1; x++) {
            int idx = y * X4PRO_PANEL_W + x;
            uint8_t old = s->displayed[idx];
            int code = 0;
            uint8_t out = epd_compose_pixel(s, x, y, &code);
            if (out != old) {
                if (x < minx) minx = x;
                if (x > maxx) maxx = x;
                if (y < miny) miny = y;
                if (y > maxy) maxy = y;
            }
            s->displayed[idx] = out;
            s->disp_code[idx] = code;
        }
    }
    s->refresh_seq++;
    if (maxx >= minx) {
        s->changed_x = minx;
        s->changed_y = miny;
        s->changed_w = maxx - minx + 1;
        s->changed_h = maxy - miny + 1;
    } else {
        s->changed_x = px0;
        s->changed_y = py0;
        s->changed_w = px1 - px0;
        s->changed_h = py1 - py0;
    }
    s->had_update = true;
    if (gray_activation) {
        if (s->lut_kind == LUT_ABSOLUTE) {
            snprintf(s->last_mode, sizeof(s->last_mode), "gray");
        } else if (s->lut_kind == LUT_TEXT) {
            snprintf(s->last_mode, sizeof(s->last_mode), "text");
        } else {
            snprintf(s->last_mode, sizeof(s->last_mode), "overlay");
        }
    } else if ((s->ctrl2 & 0x0c) != 0) {
        snprintf(s->last_mode, sizeof(s->last_mode), "full");
    } else {
        snprintf(s->last_mode, sizeof(s->last_mode), "fast");
    }
    if (s->con) {
        dpy_gfx_update(s->con, 0, 0, X4PRO_PANEL_W, X4PRO_PANEL_H);
    }
}

static uint32_t epd_transfer(SSIPeripheral *dev, uint32_t value)
{
    X4ProEpdState *s = X4PRO_EPD(dev);
    uint8_t b = value & 0xff;
    if (!s->rst_n) {
        return 0;
    }
    if (!s->dc) {
        s->cmd = b;
        s->data_len = 0;
        if (b == 0x12) {
            epd_reset_state(s, false);
        } else if (b == 0x20) {
            epd_set_busy(s, 1);
            if ((s->ctrl2 & 0x04) != 0) {
                epd_refresh(s);
            }
            epd_set_busy(s, 0);
        } else if (b == 0x32) {
            s->lut_len = 0;
            s->lut_kind = LUT_NONE;
        }
    } else {
        epd_write_byte(s, b);
    }
    return 0;
}

static void epd_dc(void *opaque, int n, int level)
{
    X4ProEpdState *s = opaque;
    s->dc = level ? 1 : 0;
}

static void epd_cs(void *opaque, int n, int level)
{
    X4ProEpdState *s = opaque;
    s->cs = level ? 1 : 0;
}

static void epd_rst(void *opaque, int n, int level)
{
    X4ProEpdState *s = opaque;
    uint8_t old = s->rst_n;
    s->rst_n = level ? 1 : 0;
    if (!s->rst_n && old) {
        epd_reset_state(s, false);
    }
}

static void epd_instance_init(Object *obj)
{
    X4ProEpdState *s = X4PRO_EPD(obj);
    qdev_init_gpio_in_named(DEVICE(obj), epd_dc, "dc", 1);
    qdev_init_gpio_in_named(DEVICE(obj), epd_cs, "cs", 1);
    qdev_init_gpio_in_named(DEVICE(obj), epd_rst, "rst", 1);
    memset(s->bw, 0xff, sizeof(s->bw));
    memset(s->red, 0xff, sizeof(s->red));
    memset(s->displayed, 255, sizeof(s->displayed));
    memset(s->disp_code, 0, sizeof(s->disp_code));
    s->rst_n = 1;
    epd_reset_state(s, false);
    snprintf(s->last_mode, sizeof(s->last_mode), "none");
}

static void epd_realize(SSIPeripheral *dev, Error **errp)
{
    X4ProEpdState *s = X4PRO_EPD(dev);
    s->con = graphic_console_init(DEVICE(dev), 0, &epd_gfx_ops, s);
    qemu_console_resize(s->con, X4PRO_PANEL_W, X4PRO_PANEL_H);
    epd_gfx_update(s);
    epd_set_busy(s, 0);
}

static void epd_class_init(ObjectClass *klass, void *data)
{
    SSIPeripheralClass *ssc = SSI_PERIPHERAL_CLASS(klass);
    ssc->transfer = epd_transfer;
    ssc->cs_polarity = SSI_CS_NONE;
    ssc->realize = epd_realize;
}

static const TypeInfo epd_info = {
    .name = TYPE_X4PRO_EPD,
    .parent = TYPE_SSI_PERIPHERAL,
    .instance_size = sizeof(X4ProEpdState),
    .instance_init = epd_instance_init,
    .class_init = epd_class_init,
};

void x4pro_epd_set_gpio(X4ProEpdState *s, Esp32GpioState *gpio)
{
    s->gpio = gpio;
    epd_set_busy(s, 0);
}

const char *x4pro_epd_last_mode(const X4ProEpdState *s)
{
    return s->last_mode;
}

void x4pro_epd_dump(X4ProEpdState *s, const char *prefix)
{
    char path[600];
    FILE *f;

    snprintf(path, sizeof(path), "%s.gray", prefix);
    f = fopen(path, "wb");
    if (f) {
        fwrite(s->displayed, 1, sizeof(s->displayed), f);
        fclose(f);
    }
    snprintf(path, sizeof(path), "%s.code", prefix);
    f = fopen(path, "wb");
    if (f) {
        fwrite(s->disp_code, 1, sizeof(s->disp_code), f);
        fclose(f);
    }
    snprintf(path, sizeof(path), "%s.bw", prefix);
    f = fopen(path, "wb");
    if (f) {
        fwrite(s->bw, 1, sizeof(s->bw), f);
        fclose(f);
    }
    snprintf(path, sizeof(path), "%s.red", prefix);
    f = fopen(path, "wb");
    if (f) {
        fwrite(s->red, 1, sizeof(s->red), f);
        fclose(f);
    }
}

static void epd_register_types(void)
{
    type_register_static(&epd_info);
}

type_init(epd_register_types)
