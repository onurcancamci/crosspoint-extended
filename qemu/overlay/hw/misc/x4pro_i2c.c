/*
 * Xteink X4 Pro I2C board peripherals: BM8563/PCF8563 RTC and CW2017 gauge.
 */
#include "qemu/osdep.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "hw/misc/x4pro_i2c.h"

static inline uint8_t to_bcd(unsigned v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

static int64_t rtc_now_ms(X4ProRtcState *s)
{
    int64_t elapsed = qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL);
    if (s->epoch_base_s == 0) {
        /* 2026-01-01 00:00:00 UTC */
        return (int64_t)1767225600 * 1000 + elapsed;
    }
    return s->epoch_base_s * 1000 + elapsed;
}

void x4pro_rtc_set_time(X4ProRtcState *s, int64_t epoch_seconds)
{
    s->epoch_base_s = epoch_seconds - qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) / 1000;
}

static uint8_t rtc_read_reg(X4ProRtcState *s, uint16_t reg)
{
    if (reg >= 0x02 && reg <= 0x08) {
        int64_t sec = rtc_now_ms(s) / 1000;
        struct tm tm;
        time_t t = (time_t)sec;
        gmtime_r(&t, &tm);
        uint8_t b = 0;
        switch (reg) {
        case 0x02: b = to_bcd(tm.tm_sec) & 0x7f; break;
        case 0x03: b = to_bcd(tm.tm_min) & 0x7f; break;
        case 0x04: b = to_bcd(tm.tm_hour) & 0x3f; break;
        case 0x05: b = to_bcd(tm.tm_mday) & 0x3f; break;
        case 0x06: b = to_bcd(tm.tm_wday == 0 ? 7 : tm.tm_wday) & 0x07; break;
        case 0x07: b = to_bcd(tm.tm_mon + 1) & 0x1f; break;
        case 0x08: b = to_bcd((tm.tm_year + 1900) % 100); break;
        }
        return b;
    }
    if (reg < sizeof(s->regs)) return s->regs[reg];
    return 0;
}

static int rtc_event(I2CSlave *dev, enum i2c_event event)
{
    X4ProRtcState *s = X4PRO_RTC(dev);
    if (event == I2C_START_SEND) s->reg_bytes = 0;
    return 0;
}
static int rtc_send(I2CSlave *dev, uint8_t data)
{
    X4ProRtcState *s = X4PRO_RTC(dev);
    if (s->reg_bytes == 0) {
        s->reg = data;
        s->reg_bytes = 1;
    } else {
        if (s->reg < sizeof(s->regs)) s->regs[s->reg] = data;
        s->reg = (s->reg + 1) & 0x0f;
    }
    return 0;
}
static uint8_t rtc_recv(I2CSlave *dev)
{
    X4ProRtcState *s = X4PRO_RTC(dev);
    uint8_t b = rtc_read_reg(s, s->reg);
    s->reg = (s->reg + 1) & 0x0f;
    return b;
}
static void rtc_reset(DeviceState *dev)
{
    X4ProRtcState *s = X4PRO_RTC(dev);
    memset(s->regs, 0, sizeof(s->regs));
    s->reg = 0;
    s->reg_bytes = 0;
    s->epoch_base_s = 0;
}

static int gauge_event(I2CSlave *dev, enum i2c_event event)
{
    X4ProGaugeState *s = X4PRO_GAUGE(dev);
    if (event == I2C_START_SEND) s->reg_bytes = 0;
    return 0;
}
static int gauge_send(I2CSlave *dev, uint8_t data)
{
    X4ProGaugeState *s = X4PRO_GAUGE(dev);
    if (s->reg_bytes == 0) {
        s->reg = data;
        s->reg_bytes = 1;
    } else {
        if (s->reg < sizeof(s->regs)) s->regs[s->reg] = data;
        if (s->reg == 0x08) {
            /* mode register: accept normal/restart/default writes */
        }
        s->reg = (s->reg + 1) % sizeof(s->regs);
    }
    return 0;
}
static uint8_t gauge_recv(I2CSlave *dev)
{
    X4ProGaugeState *s = X4PRO_GAUGE(dev);
    uint16_t reg = s->reg;
    uint8_t b = 0;
    uint32_t raw = (uint32_t)s->millivolts * 16 / 5;
    if (raw > 0x3fff) raw = 0x3fff;
    if (reg == 0x00) {
        b = 0x0d; /* running version */
    } else if (reg == 0x02) {
        b = (raw >> 8) & 0x3f;
    } else if (reg == 0x03) {
        b = raw & 0xff;
    } else if (reg == 0x04) {
        b = s->soc;
    } else if (reg == 0x0b) {
        b = (uint8_t)(0x80 | (s->regs[0x0b] & 0x7f));
    } else if (reg < sizeof(s->regs)) {
        b = s->regs[reg];
    }
    s->reg = (s->reg + 1) % sizeof(s->regs);
    return b;
}
static void gauge_reset(DeviceState *dev)
{
    X4ProGaugeState *s = X4PRO_GAUGE(dev);
    memset(s->regs, 0, sizeof(s->regs));
    s->reg = 0;
    s->reg_bytes = 0;
    s->soc = 80;
    s->millivolts = 4000;
}
void x4pro_gauge_set_percent(X4ProGaugeState *s, unsigned percent)
{
    if (percent > 100) percent = 100;
    s->soc = percent;
    s->millivolts = 3000 + percent * 12;
}

static void rtc_class_init(ObjectClass *klass, void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    I2CSlaveClass *k = I2C_SLAVE_CLASS(klass);
    k->event = rtc_event; k->send = rtc_send; k->recv = rtc_recv;
    dc->legacy_reset = rtc_reset;
    dc->desc = "X4 Pro PCF8563 RTC";
}
static const TypeInfo rtc_info = {
    .name = TYPE_X4PRO_RTC, .parent = TYPE_I2C_SLAVE,
    .instance_size = sizeof(X4ProRtcState), .class_init = rtc_class_init,
};
static void gauge_class_init(ObjectClass *klass, void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    I2CSlaveClass *k = I2C_SLAVE_CLASS(klass);
    k->event = gauge_event; k->send = gauge_send; k->recv = gauge_recv;
    dc->legacy_reset = gauge_reset;
    dc->desc = "X4 Pro CW2017 gauge";
}
static const TypeInfo gauge_info = {
    .name = TYPE_X4PRO_GAUGE, .parent = TYPE_I2C_SLAVE,
    .instance_size = sizeof(X4ProGaugeState), .class_init = gauge_class_init,
};
static void x4pro_i2c_register(void)
{
    type_register_static(&rtc_info);
    type_register_static(&gauge_info);
}
type_init(x4pro_i2c_register)
