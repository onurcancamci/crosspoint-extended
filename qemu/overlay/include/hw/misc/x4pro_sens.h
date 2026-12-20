#pragma once

#include "hw/sysbus.h"

#define TYPE_X4PRO_SENS "x4pro.sens"
#define X4PRO_SENS(obj) OBJECT_CHECK(X4ProSensState, (obj), TYPE_X4PRO_SENS)

typedef struct X4ProSensState {
    SysBusDevice parent_obj;
    MemoryRegion iomem;
    uint32_t regs[0x40];
} X4ProSensState;
