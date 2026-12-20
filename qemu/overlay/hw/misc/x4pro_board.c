/*
 * X4 Pro board harness control device.
 *
 * Accepts newline-delimited commands on a host chardev and exposes panel
 * geometry, refresh counter, frame dumps, touch/button injection and board
 * peripheral state to the Python session daemon.
 */
#include "qemu/osdep.h"
#include "qemu/module.h"
#include "qapi/error.h"
#include "chardev/char-fe.h"
#include "hw/qdev-properties.h"
#include "hw/qdev-properties-system.h"
#include "hw/misc/x4pro_board.h"
#include "sysemu/runstate.h"
#include "sysemu/sysemu.h"

static void __attribute__((format(printf, 2, 3))) board_reply(X4ProBoardState *s, const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof(buf) - 1) n = sizeof(buf) - 1;
    if (qemu_chr_fe_backend_connected(&s->chr)) {
        qemu_chr_fe_write_all(&s->chr, (const uint8_t *)buf, n);
    }
}

static void board_status_json(X4ProBoardState *s, const char *extra)
{
    X4ProEpdState *e = s->epd;
    board_reply(s,
                "{\"ok\":true,\"refresh_seq\":%u,\"mode\":\"%s\","
                "\"changed_rect\":[%d,%d,%d,%d],\"panel\":[%d,%d]%s}\n",
                e ? e->refresh_seq : 0, e ? e->last_mode : "none",
                e ? e->changed_x : 0, e ? e->changed_y : 0, e ? e->changed_w : 0, e ? e->changed_h : 0,
                X4PRO_PANEL_W, X4PRO_PANEL_H, extra ? extra : "");
}

static void board_key(X4ProBoardState *s, const char *name, int down)
{
    if (!s->gpio) return;
    int level = down ? 0 : 1; /* active-low keys */
    if (!strcmp(name, "up") || !strcmp(name, "left") || !strcmp(name, "prev")) {
        esp32_gpio_set_ext_input(s->gpio, 0, level);
    } else if (!strcmp(name, "down") || !strcmp(name, "right") || !strcmp(name, "next")) {
        esp32_gpio_set_ext_input(s->gpio, 7, level);
    } else if (!strcmp(name, "power")) {
        esp32_gpio_set_ext_input(s->gpio, 3, level);
    } else if (!strcmp(name, "home") && s->gt911) {
        x4pro_gt911_set_home(s->gt911, down);
    }
}

static void board_process_line(X4ProBoardState *s, char *line)
{
    char *tok[8] = {0};
    int ntok = 0;
    char *p = line;
    while (*p && ntok < 8) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        tok[ntok++] = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) *p++ = '\0';
    }
    if (ntok == 0) return;
    if (!strcmp(tok[0], "PING")) {
        board_reply(s, "{\"ok\":true,\"pong\":true}\n");
    } else if (!strcmp(tok[0], "STATUS") || !strcmp(tok[0], "SEQ")) {
        board_status_json(s, NULL);
    } else if (!strcmp(tok[0], "FRAME") && ntok >= 2 && s->epd) {
        x4pro_epd_dump(s->epd, tok[1]);
        board_status_json(s, NULL);
    } else if (!strcmp(tok[0], "TOUCH") && ntok >= 4 && s->gt911) {
        int sx = atoi(tok[1]);
        int sy = atoi(tok[2]);
        if (sx < 0) sx = 0;
        if (sx > 479) sx = 479;
        if (sy < 0) sy = 0;
        if (sy > 799) sy = 799;
        if (!strcmp(tok[3], "up")) {
            x4pro_gt911_set_touch(s->gt911, false, sx, sy);
        } else {
            x4pro_gt911_set_touch(s->gt911, true, sx, sy);
        }
        board_reply(s, "{\"ok\":true}\n");
    } else if (!strcmp(tok[0], "KEY") && ntok >= 3) {
        board_key(s, tok[1], !strcmp(tok[2], "down"));
        board_reply(s, "{\"ok\":true}\n");
    } else if (!strcmp(tok[0], "PERIPH") && ntok >= 3) {
        if (!strcmp(tok[1], "battery") && s->gauge) {
            x4pro_gauge_set_percent(s->gauge, atoi(tok[2]));
            board_reply(s, "{\"ok\":true}\n");
        } else if (!strcmp(tok[1], "usb") && s->gpio) {
            s->usb_present = !strcmp(tok[2], "on") || !strcmp(tok[2], "1");
            esp32_gpio_set_ext_input(s->gpio, 21, s->usb_present ? 1 : 0);
            board_reply(s, "{\"ok\":true}\n");
        } else if (!strcmp(tok[1], "time") && s->rtc) {
            x4pro_rtc_set_time(s->rtc, strtoll(tok[2], NULL, 10));
            board_reply(s, "{\"ok\":true}\n");
        } else {
            board_reply(s, "{\"ok\":false,\"error\":\"unknown periph\"}\n");
        }
    } else if (!strcmp(tok[0], "RESET")) {
        qemu_system_reset_request(SHUTDOWN_CAUSE_GUEST_RESET);
        board_reply(s, "{\"ok\":true}\n");
    } else {
        board_reply(s, "{\"ok\":false,\"error\":\"unknown command\"}\n");
    }
}

static int board_can_read(void *opaque)
{
    X4ProBoardState *s = opaque;
    return (int)(sizeof(s->line) - s->line_len);
}

static void board_read(void *opaque, const uint8_t *buf, int size)
{
    X4ProBoardState *s = opaque;
    for (int i = 0; i < size; i++) {
        char c = buf[i];
        if (c == '\r') continue;
        if (c == '\n') {
            s->line[s->line_len] = '\0';
            board_process_line(s, s->line);
            s->line_len = 0;
        } else if (s->line_len < (int)sizeof(s->line) - 1) {
            s->line[s->line_len++] = c;
        }
    }
}

static void board_event(void *opaque, QEMUChrEvent event)
{
}

static void board_realize(DeviceState *dev, Error **errp)
{
    X4ProBoardState *s = X4PRO_BOARD(dev);
    if (qemu_chr_fe_backend_connected(&s->chr)) {
        qemu_chr_fe_set_handlers(&s->chr, board_can_read, board_read, board_event,
                                 NULL, s, NULL, true);
    }
}

static Property board_properties[] = {
    DEFINE_PROP_CHR("chardev", X4ProBoardState, chr),
    DEFINE_PROP_END_OF_LIST(),
};

static void board_class_init(ObjectClass *klass, void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = board_realize;
    device_class_set_props(dc, board_properties);
}

static const TypeInfo board_info = {
    .name = TYPE_X4PRO_BOARD,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(X4ProBoardState),
    .class_init = board_class_init,
};

void x4pro_board_attach(X4ProBoardState *s, Esp32GpioState *gpio, X4ProEpdState *epd,
                        X4ProGt911State *gt911, X4ProRtcState *rtc, X4ProGaugeState *gauge)
{
    s->gpio = gpio;
    s->epd = epd;
    s->gt911 = gt911;
    s->rtc = rtc;
    s->gauge = gauge;
    if (gpio) {
        esp32_gpio_set_ext_input(gpio, 0, 1);   /* Left / Up key idle */
        esp32_gpio_set_ext_input(gpio, 7, 1);   /* Right / Down key idle */
        esp32_gpio_set_ext_input(gpio, 3, 1);   /* Power key idle */
        esp32_gpio_set_ext_input(gpio, 10, 1);  /* GT911 IRQ idle */
        esp32_gpio_set_ext_input(gpio, 6, 0);   /* EPD BUSY idle */
        esp32_gpio_set_ext_input(gpio, 21, 0);  /* charger STAT */
    }
    if (epd) {
        x4pro_epd_set_gpio(epd, gpio);
    }
}

static void board_register_types(void)
{
    type_register_static(&board_info);
}

type_init(board_register_types)
