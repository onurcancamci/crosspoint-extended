/*
 * Minimal ESP32-S3 SENS/SAR-ADC register model for the ADC calibration
 * constructor and Arduino analog reads. The conversion completes immediately
 * with a mid-scale result; timing is not modelled.
 */
#include "qemu/osdep.h"
#include "qemu/module.h"
#include "qapi/error.h"
#include "hw/sysbus.h"
#include "hw/misc/x4pro_sens.h"

#define SENS_MEAS1_CTRL2 0x0c
#define SENS_MEAS2_CTRL2 0x30
#define SENS_MEAS_DONE   (1u << 16)
#define SENS_MEAS_START  (1u << 17)

static void x4pro_sens_complete(uint32_t *reg, uint32_t value)
{
    uint32_t v = *reg;
    if (v & SENS_MEAS_START) {
        v = (v & ~0xffffu) | 0x0800u | SENS_MEAS_DONE;
    } else {
        v &= ~SENS_MEAS_DONE;
    }
    *reg = v;
}

static uint64_t x4pro_sens_read(void *opaque, hwaddr addr, unsigned size)
{
    X4ProSensState *s = X4PRO_SENS(opaque);
    if (addr + size > sizeof(s->regs)) {
        return 0;
    }
    return s->regs[addr >> 2];
}

static void x4pro_sens_write(void *opaque, hwaddr addr, uint64_t value, unsigned size)
{
    X4ProSensState *s = X4PRO_SENS(opaque);
    if (addr + size > sizeof(s->regs) || (addr & 3)) {
        return;
    }
    s->regs[addr >> 2] = (uint32_t)value;
    if (addr == SENS_MEAS1_CTRL2) {
        x4pro_sens_complete(&s->regs[addr >> 2], (uint32_t)value);
    } else if (addr == SENS_MEAS2_CTRL2) {
        x4pro_sens_complete(&s->regs[addr >> 2], (uint32_t)value);
    }
}

static const MemoryRegionOps x4pro_sens_ops = {
    .read = x4pro_sens_read,
    .write = x4pro_sens_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 4,
    .valid.max_access_size = 4,
};

static void x4pro_sens_realize(DeviceState *dev, Error **errp)
{
    X4ProSensState *s = X4PRO_SENS(dev);
    SysBusDevice *sbd = SYS_BUS_DEVICE(dev);
    memory_region_init_io(&s->iomem, OBJECT(s), &x4pro_sens_ops, s, "x4pro.sens", sizeof(s->regs));
    sysbus_init_mmio(sbd, &s->iomem);
}

static void x4pro_sens_class_init(ObjectClass *klass, void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    dc->realize = x4pro_sens_realize;
}

static const TypeInfo x4pro_sens_info = {
    .name = TYPE_X4PRO_SENS,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(X4ProSensState),
    .class_init = x4pro_sens_class_init,
};

static void x4pro_sens_register_types(void)
{
    type_register_static(&x4pro_sens_info);
}

type_init(x4pro_sens_register_types)
