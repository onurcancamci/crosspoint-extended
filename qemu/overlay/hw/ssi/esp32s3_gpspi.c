/*
 * ESP32-S3 GPSPI2/GPSPI3 (general-purpose SPI master) minimal model.
 * Supports the CPU-controlled (non-DMA) transactions used by Arduino SPI.
 */
#include "qemu/osdep.h"
#include "qemu/log.h"
#include <stdlib.h>
#include "qemu/module.h"
#include "qapi/error.h"
#include "hw/ssi/esp32s3_gpspi.h"
#include "hw/qdev-properties.h"

#define GPSPI_CMD   0x00
#define GPSPI_ADDR  0x04
#define GPSPI_CTRL  0x08
#define GPSPI_CLOCK 0x0c
#define GPSPI_USER  0x10
#define GPSPI_USER1 0x14
#define GPSPI_USER2 0x18
#define GPSPI_MSDLEN 0x1c
#define GPSPI_MISC  0x20
#define GPSPI_W0    0x98
#define GPSPI_CLK_GATE 0xdc

static uint32_t gpspi_get32(ESP32S3GpspiState *s, hwaddr off)
{
    if (off >= ESP32S3_GPSPI_REG_SIZE - 3) {
        return 0;
    }
    return s->regs[off >> 2];
}

static void gpspi_set32(ESP32S3GpspiState *s, hwaddr off, uint32_t v)
{
    if (off >= ESP32S3_GPSPI_REG_SIZE - 3) {
        return;
    }
    s->regs[off >> 2] = v;
}

static void gpspi_transfer(ESP32S3GpspiState *s)
{
    uint32_t user = gpspi_get32(s, GPSPI_USER);
    uint32_t user1 = gpspi_get32(s, GPSPI_USER1);
    uint32_t user2 = gpspi_get32(s, GPSPI_USER2);
    uint32_t ms_dlen = gpspi_get32(s, GPSPI_MSDLEN);
    int bits = (ms_dlen & 0x3ffff) + 1;
    int bytes = (bits + 7) / 8;
    bool tx = (user & (1u << 27)) != 0;
    bool rx = (user & (1u << 28)) != 0;

    if (bytes > 64) {
        bytes = 64;
    }
    if (user & (1u << 31)) {
        int cbits = ((user2 >> 28) & 0xf) + 1;
        int cbytes = (cbits + 7) / 8;
        uint16_t cmd = user2 & 0xffff;
        for (int i = cbytes - 1; i >= 0; i--) {
            ssi_transfer(s->spi, (cmd >> (i * 8)) & 0xff);
        }
    }
    if (user & (1u << 30)) {
        int abits = ((user1 >> 27) & 0x1f) + 1;
        int abytes = (abits + 7) / 8;
        uint32_t addr = gpspi_get32(s, GPSPI_ADDR);
        for (int i = abytes - 1; i >= 0; i--) {
            ssi_transfer(s->spi, (addr >> (i * 8)) & 0xff);
        }
    }
    if (user & (1u << 29)) {
        int dummy = (user1 & 0xff) + 1;
        int dbytes = (dummy + 7) / 8;
        for (int i = 0; i < dbytes; i++) {
            ssi_transfer(s->spi, 0);
        }
    }
    uint8_t *dbuf = g_malloc0(bytes);
    uint32_t tchan = 0, rchan = 0;
    bool dma_tx = false, dma_rx = false;
    if (s->gdma) {
        if (tx && esp_gdma_get_channel_periph_started(s->gdma, GDMA_SPI2, ESP_GDMA_OUT_IDX, &tchan)) {
            if (esp_gdma_read_channel(s->gdma, tchan, dbuf, bytes)) {
                dma_tx = true;
            }
        }
        if (rx && esp_gdma_get_channel_periph_started(s->gdma, GDMA_SPI2, ESP_GDMA_IN_IDX, &rchan)) {
            dma_rx = true;
        }
    }
    uint8_t *rbuf = rx ? g_malloc0(bytes) : NULL;
    for (int i = 0; i < bytes; i++) {
        uint8_t out;
        if (dma_tx) {
            out = dbuf[i];
        } else {
            out = tx ? s->data_buf[i] : 0;
        }
        uint32_t in = ssi_transfer(s->spi, out);
        if (rx) {
            if (dma_rx) {
                rbuf[i] = in & 0xff;
            } else {
                s->data_buf[i] = in & 0xff;
            }
        }
    }
    if (dma_rx) {
        esp_gdma_write_channel(s->gdma, rchan, rbuf, bytes);
    }
    g_free(rbuf);
    g_free(dbuf);
}

static uint64_t gpspi_read(void *opaque, hwaddr addr, unsigned size)
{
    ESP32S3GpspiState *s = ESP32S3_GPSPI(opaque);
    if (addr >= GPSPI_W0 && addr < GPSPI_W0 + 64) {
        uint32_t off = addr - GPSPI_W0;
        uint32_t v = 0;
        for (int i = 0; i < 4 && off + i < 64; i++) {
            v |= (uint32_t)s->data_buf[off + i] << (i * 8);
        }
        return v;
    }
    if (addr == GPSPI_CMD) {
        return 0;
    }
    if (addr == GPSPI_CLK_GATE) {
        return gpspi_get32(s, GPSPI_CLK_GATE);
    }
    if (addr + 4 <= ESP32S3_GPSPI_REG_SIZE) {
        return gpspi_get32(s, addr);
    }
    return 0;
}

static void gpspi_write(void *opaque, hwaddr addr, uint64_t value, unsigned size)
{
    ESP32S3GpspiState *s = ESP32S3_GPSPI(opaque);
    if (addr >= GPSPI_W0 && addr < GPSPI_W0 + 64) {
        uint32_t off = addr - GPSPI_W0;
        for (unsigned i = 0; i < size && off + i < 64; i++) {
            s->data_buf[off + i] = (value >> (i * 8)) & 0xff;
        }
        return;
    }
    if (addr == GPSPI_CMD) {
        if (value & (1u << 24)) {
            gpspi_transfer(s);
        }
        /* USR and UPDATE self-clear; keep the remaining bits */
        gpspi_set32(s, GPSPI_CMD, (uint32_t)value & ~((1u << 24) | (1u << 23)));
        return;
    }
    if (addr + 4 <= ESP32S3_GPSPI_REG_SIZE) {
        gpspi_set32(s, addr, (uint32_t)value);
    }
}

static const MemoryRegionOps gpspi_ops = {
    .read = gpspi_read,
    .write = gpspi_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 1,
    .valid.max_access_size = 4,
};

static void gpspi_reset(DeviceState *dev)
{
    ESP32S3GpspiState *s = ESP32S3_GPSPI(dev);
    memset(s->regs, 0, sizeof(s->regs));
    memset(s->data_buf, 0, sizeof(s->data_buf));
}

static void gpspi_init(Object *obj)
{
    ESP32S3GpspiState *s = ESP32S3_GPSPI(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);
    memory_region_init_io(&s->iomem, obj, &gpspi_ops, s, TYPE_ESP32S3_GPSPI, ESP32S3_GPSPI_REG_SIZE);
    sysbus_init_mmio(sbd, &s->iomem);
    s->spi = ssi_create_bus(DEVICE(s), "spi");
}

static Property gpspi_properties[] = {
    DEFINE_PROP_END_OF_LIST(),
};

static void gpspi_class_init(ObjectClass *klass, void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    device_class_set_legacy_reset(dc, gpspi_reset);
    dc->realize = NULL;
    device_class_set_props(dc, gpspi_properties);
}

static const TypeInfo gpspi_info = {
    .name = TYPE_ESP32S3_GPSPI,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(ESP32S3GpspiState),
    .instance_init = gpspi_init,
    .class_init = gpspi_class_init,
};

SSIBus *esp32s3_gpspi_get_bus(ESP32S3GpspiState *s)
{
    return s->spi;
}

void esp32s3_gpspi_set_gdma(ESP32S3GpspiState *s, ESPGdmaState *gdma)
{
    s->gdma = gdma;
}

static void gpspi_register_types(void)
{
    type_register_static(&gpspi_info);
}

type_init(gpspi_register_types)
