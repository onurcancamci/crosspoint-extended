#pragma once

#include "hw/i2c/i2c.h"

#define TYPE_X4PRO_RTC "x4pro.pcf8563"
#define X4PRO_RTC(obj) OBJECT_CHECK(X4ProRtcState, (obj), TYPE_X4PRO_RTC)
typedef struct X4ProRtcState {
    I2CSlave parent_obj;
    uint16_t reg;
    int reg_bytes;
    int64_t epoch_base_s;
    uint8_t regs[16];
} X4ProRtcState;
void x4pro_rtc_set_time(X4ProRtcState *s, int64_t epoch_seconds);

#define TYPE_X4PRO_GAUGE "x4pro.cw2017"
#define X4PRO_GAUGE(obj) OBJECT_CHECK(X4ProGaugeState, (obj), TYPE_X4PRO_GAUGE)
typedef struct X4ProGaugeState {
    I2CSlave parent_obj;
    uint16_t reg;
    int reg_bytes;
    uint8_t regs[0x60];
    uint8_t soc;
    uint16_t millivolts;
} X4ProGaugeState;
void x4pro_gauge_set_percent(X4ProGaugeState *s, unsigned percent);
