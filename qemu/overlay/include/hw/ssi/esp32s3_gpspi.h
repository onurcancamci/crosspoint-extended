#pragma once

#include "hw/sysbus.h"
#include "hw/ssi/ssi.h"
#include "hw/dma/esp_gdma.h"

#define TYPE_ESP32S3_GPSPI "ssi.esp32s3.gpspi"
#define ESP32S3_GPSPI(obj) OBJECT_CHECK(ESP32S3GpspiState, (obj), TYPE_ESP32S3_GPSPI)

#define ESP32S3_GPSPI_REG_SIZE 0x100

typedef struct ESP32S3GpspiState {
    SysBusDevice parent_obj;
    MemoryRegion iomem;
    SSIBus *spi;
    uint32_t regs[ESP32S3_GPSPI_REG_SIZE / 4];
    uint8_t data_buf[64];
    ESPGdmaState *gdma;
} ESP32S3GpspiState;

SSIBus *esp32s3_gpspi_get_bus(ESP32S3GpspiState *s);
void esp32s3_gpspi_set_gdma(ESP32S3GpspiState *s, ESPGdmaState *gdma);
