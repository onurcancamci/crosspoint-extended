/*
 * ESP32-S3 ICache emulation
 *
 * Copyright (c) 2024 Espressif Systems (Shanghai) Co. Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 or
 * (at your option) any later version.
 */


#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "qemu/error-report.h"
#include "exec/address-spaces.h"
#include "hw/hw.h"
#include "hw/sysbus.h"
#include "hw/irq.h"
#include "hw/qdev-properties.h"
#include "hw/misc/esp32s3_cache.h"
#include "hw/misc/esp32s3_xts_aes.h"
#include "sysemu/block-backend-io.h"
#include "hw/misc/esp32s3_reg.h"


#define CACHE_DEBUG      0
#define CACHE_WARNING    0


/**
 * @brief Checks that the enable flag is enabled in the I/O register. If that's the case,
 *        `done` flag is returned and the `enable` flag is cleared from register.
 *        Else, 0 is returned.
*/
static inline uint32_t check_and_reset_ena(uint32_t* hwreg, uint32_t ena_mask, uint32_t done_mask)
{
    uint32_t regval = *hwreg;

    if (regval & ena_mask) {
        regval &= ~ena_mask;
        regval |= done_mask;
        *hwreg = regval;
    }

    return regval;
}


static inline uint32_t esp32s3_read_mmu_value(ESP32S3CacheState *s, hwaddr reg_addr)
{
    /* Make the assumption that the address is aligned on sizeof(uint32_t) */
    const uint32_t index = reg_addr / sizeof(uint32_t);
    return (uint32_t) s->mmu[index].val;
}


static void esp32s3_mmu_invalidate_page(ESP32S3CacheState *s, hwaddr virt_addr, hwaddr phys_addr, bool is_psram, bool clear_mr)
{
    IOMMUTLBEvent event = {
        .type = IOMMU_NOTIFIER_UNMAP,
        .entry = {
            .target_as = is_psram ? &s->psram_as : &s->flash_as,
            .iova = virt_addr,
            .translated_addr = phys_addr,
            .addr_mask = ESP32S3_PAGE_SIZE - 1,
        }
    };
    memory_region_notify_iommu(&s->iommu, 0, event);

    /* If the page was mapped to flash, clear the content */
    if (!is_psram && clear_mr) {
        const uint32_t invalid_value = 0xdeadbeef;
        uint32_t* cache_word_data = (void*) ((uintptr_t) memory_region_get_ram_ptr(&s->flash_mr) + phys_addr);

        for (int i = 0; i < ESP32S3_PAGE_SIZE / sizeof(invalid_value); i++) {
            cache_word_data[i] = invalid_value;
        }
    }
}


static inline void esp32s3_write_mmu_value(ESP32S3CacheState *s, hwaddr reg_addr, uint32_t value)
{
    ESP32S3XtsAesClass *xts_aes_class = ESP32S3_XTS_AES_GET_CLASS(s->xts_aes);
    /* Make the assumption that the address is aligned on sizeof(uint32_t) */
    const uint32_t index = reg_addr / sizeof(uint32_t);
    /* Reserved bits shall always be 0 */
    ESP32S3MMUEntry e = { .val = value };
    const ESP32S3MMUEntry former = s->mmu[index];
    /* Always keep reserved as 0 */
    e.reserved = 0;
#if CACHE_DEBUG
    info_report("[CACHE] esp32s3_write_mmu_value 0x%lx = %08x, index=%d", reg_addr, value, index);
#endif
    if (former.val != e.val) {
        /* The entry contains the index of the 64KB block from the flash memory */
        const uint32_t physical_address = e.page_number * ESP32S3_PAGE_SIZE;
        const uint32_t former_physaddr = former.page_number * ESP32S3_PAGE_SIZE;
        const uint32_t virtaddr = index * ESP32S3_PAGE_SIZE;
        /* Invalidate the former mapping and clear the MR if and only if this is an "invalidate" operation */
        esp32s3_mmu_invalidate_page(s, virtaddr, former_physaddr, former.type == ESP32S3_MMU_TYPE_PSRAM, e.invalid);

        if (!e.invalid) {
            if (e.type == ESP32S3_MMU_TYPE_FLASH && s->flash_blk != NULL) {
                uint8_t* cache_data = ((uint8_t*) memory_region_get_ram_ptr(&s->flash_mr)) + physical_address;
                blk_pread(s->flash_blk, physical_address, ESP32S3_PAGE_SIZE, cache_data, 0);

                if (xts_aes_class->is_flash_enc_enabled(s->xts_aes)) {
                    xts_aes_class->decrypt(s->xts_aes, physical_address, cache_data, ESP32S3_PAGE_SIZE);
                }
            }
        }
        s->mmu[index].val = e.val;
    }
}



/* Translate a virtual address in one of the two external-memory windows to a
 * PSRAM physical offset, or return UINT64_MAX if the MMU entry is not a valid
 * PSRAM mapping. */
static uint64_t esp32s3_cache_vaddr_to_psram_offset(ESP32S3CacheState *s,
                                                     uint32_t vaddr,
                                                     bool instruction_bus)
{
    uint32_t base = instruction_bus ? ESP32S3_ICACHE_BASE : ESP32S3_DCACHE_BASE;
    if (vaddr < base || (uint64_t)vaddr >= (uint64_t)base + ESP32S3_EXTMEM_REGION_SIZE) {
        return UINT64_MAX;
    }
    uint32_t local = vaddr - base;
    uint32_t index = local / ESP32S3_PAGE_SIZE;
    if (index >= ESP32S3_MMU_TABLE_ENTRY_COUNT) {
        return UINT64_MAX;
    }
    ESP32S3MMUEntry e = s->mmu[index];
    if (e.invalid || e.type != ESP32S3_MMU_TYPE_PSRAM) {
        return UINT64_MAX;
    }
    uint64_t paddr = (uint64_t)e.page_number * ESP32S3_PAGE_SIZE +
                     (local % ESP32S3_PAGE_SIZE);
    if (paddr >= s->shadow_size) {
        return UINT64_MAX;
    }
    return paddr;
}

static void esp32s3_cache_dcache_sync(ESP32S3CacheState *s, uint32_t addr,
                                      uint32_t items, uint32_t op)
{
    if (!s->strict_cache || !s->shadows_ready || s->psram == NULL) {
        return;
    }
    uint64_t bytes = (uint64_t)items * ESP32S3_CACHE_BLOCK_SIZE;
    uint8_t *shadow = memory_region_get_ram_ptr(&s->dcache_mr);
    uint8_t *backing = memory_region_get_ram_ptr(&s->psram->data_mr);
    uint64_t done = 0;

    while (done < bytes) {
        uint32_t vaddr = (uint32_t)(addr + done);
        uint64_t line_rem = ESP32S3_CACHE_BLOCK_SIZE - (vaddr & (ESP32S3_CACHE_BLOCK_SIZE - 1));
        uint64_t chunk = MIN(bytes - done, line_rem);
        uint64_t paddr = esp32s3_cache_vaddr_to_psram_offset(s, vaddr, false);
        if (paddr == UINT64_MAX) {
            done += chunk;
            continue;
        }
        if (paddr + chunk > s->shadow_size) {
            chunk = s->shadow_size - paddr;
        }
        if (op & (R_EXTMEM_DCACHE_SYNC_CTRL_WRITEBACK_ENA_MASK |
                  R_EXTMEM_DCACHE_SYNC_CTRL_CLEAN_ENA_MASK)) {
            memcpy(backing + paddr, shadow + paddr, chunk);
        }
        if (op & R_EXTMEM_DCACHE_SYNC_CTRL_INVALIDATE_ENA_MASK) {
            memcpy(shadow + paddr, backing + paddr, chunk);
        }
        done += chunk;
    }
}

static void esp32s3_cache_icache_sync(ESP32S3CacheState *s, uint32_t addr,
                                      uint32_t items)
{
    if (!s->strict_cache || !s->shadows_ready || s->psram == NULL) {
        return;
    }
    uint64_t bytes = (uint64_t)items * ESP32S3_CACHE_BLOCK_SIZE;
    uint8_t *shadow = memory_region_get_ram_ptr(&s->icache_mr);
    uint8_t *backing = memory_region_get_ram_ptr(&s->psram->data_mr);
    uint64_t done = 0;

    while (done < bytes) {
        uint32_t vaddr = (uint32_t)(addr + done);
        uint64_t line_rem = ESP32S3_CACHE_BLOCK_SIZE - (vaddr & (ESP32S3_CACHE_BLOCK_SIZE - 1));
        uint64_t chunk = MIN(bytes - done, line_rem);
        uint64_t paddr = esp32s3_cache_vaddr_to_psram_offset(s, vaddr, true);
        if (paddr == UINT64_MAX) {
            done += chunk;
            continue;
        }
        if (paddr + chunk > s->shadow_size) {
            chunk = s->shadow_size - paddr;
        }
        /* Invalidate: next instruction fetch refills from PSRAM backing. */
        memcpy(shadow + paddr, backing + paddr, chunk);
        done += chunk;
    }
}

static uint64_t esp32s3_cache_read(void *opaque, hwaddr addr, unsigned int size)
{
    ESP32S3CacheState *s = ESP32S3_CACHE(opaque);
    const hwaddr index = ESP32S3_CACHE_REG_IDX(addr);
    uint64_t r = 0;

    if (addr & 0x3) {
        /* Unaligned access, should we fail? */
        error_report("[QEMU] unaligned access to the cache registers");
    }

    switch(addr) {
        case A_EXTMEM_DCACHE_CTRL:
            r = s->dcache_enable;
            break;
        case A_EXTMEM_DCACHE_CTRL1:
            r = s->dcache_enable;
            break;
        case A_EXTMEM_ICACHE_CTRL:
            r = s->icache_enable;
            break;
        case A_EXTMEM_ICACHE_CTRL1:
            r = s->icache_enable;
            break;
        /* Sync operations complete synchronously in the write handler, which
         * clears the enable bits and latches SYNC_DONE. */
        case A_EXTMEM_DCACHE_SYNC_CTRL:
            r = s->regs[index];
            break;
        case A_EXTMEM_ICACHE_SYNC_CTRL:
            r = s->regs[index];
            break;
        case A_EXTMEM_DCACHE_AUTOLOAD_CTRL:
            r = check_and_reset_ena(&s->regs[index],
                                    R_EXTMEM_DCACHE_AUTOLOAD_CTRL_AUTOLOAD_ENA_MASK,
                                    R_EXTMEM_DCACHE_AUTOLOAD_CTRL_AUTOLOAD_DONE_MASK);
            break;
        case A_EXTMEM_ICACHE_AUTOLOAD_CTRL:
            r = check_and_reset_ena(&s->regs[index],
                                    R_EXTMEM_ICACHE_AUTOLOAD_CTRL_AUTOLOAD_ENA_MASK,
                                    R_EXTMEM_ICACHE_AUTOLOAD_CTRL_AUTOLOAD_DONE_MASK);
            break;
        case A_EXTMEM_DCACHE_PRELOAD_CTRL:
            r = check_and_reset_ena(&s->regs[index],
                                    R_EXTMEM_DCACHE_PRELOAD_CTRL_PRELOAD_ENA_MASK,
                                    R_EXTMEM_DCACHE_PRELOAD_CTRL_PRELOAD_DONE_MASK);
            break;
        case A_EXTMEM_ICACHE_PRELOAD_CTRL:
            r = check_and_reset_ena(&s->regs[index],
                                    R_EXTMEM_ICACHE_PRELOAD_CTRL_PRELOAD_ENA_MASK,
                                    R_EXTMEM_ICACHE_PRELOAD_CTRL_PRELOAD_DONE_MASK);
            break;
        case A_EXTMEM_DCACHE_FREEZE:
            r = s->regs[index];
            break;
        case A_EXTMEM_ICACHE_FREEZE:
            r = s->regs[index];
            break;
        case A_EXTMEM_CACHE_STATE:
            /* Return the state of ICache as idle:
             * 1: Idle
             * 0: Busy/Not idle */
            r = 1 << R_EXTMEM_CACHE_STATE_DCACHE_STATE_SHIFT;
            r |= 1 << R_EXTMEM_CACHE_STATE_ICACHE_STATE_SHIFT;
            break;
        case A_EXTMEM_DCACHE_SYNC_SIZE:
            break;

        case ESP32S3_MMU_TABLE_OFFSET ... (ESP32S3_MMU_TABLE_OFFSET + ESP32S3_MMU_SIZE):
#if CACHE_WARNING
            info_report("[CACHE] Reading 0x%lx (0x%lx)", addr, r);
#endif
            r = esp32s3_read_mmu_value(s, addr - ESP32S3_MMU_TABLE_OFFSET);
            break;
        default:
#if CACHE_WARNING
            warn_report("[CACHE] Unsupported read to 0x%lx", addr);
#endif
            break;
    }

#if CACHE_DEBUG
    info_report("[CACHE] Reading 0x%lx (0x%lx)", addr, r);
#endif

    return r;
}

static void esp32s3_cache_write(void *opaque, hwaddr addr, uint64_t value,
                                unsigned int size)
{
    ESP32S3CacheState *s = ESP32S3_CACHE(opaque);

    const hwaddr index = ESP32S3_CACHE_REG_IDX(addr);

    if (index < ESP32S3_CACHE_REG_COUNT) {
        switch (addr) {
            case A_EXTMEM_DCACHE_CTRL:
                s->dcache_enable = value & 1;
                break;
            case A_EXTMEM_DCACHE_CTRL1:
                s->dcache_enable = value & 1;
                break;
            case A_EXTMEM_ICACHE_CTRL:
                s->icache_enable = value & 1;
                break;
            case A_EXTMEM_ICACHE_CTRL1:
                s->icache_enable = value & 1;
                break;
            case A_EXTMEM_ICACHE_FREEZE:
                if (value & R_EXTMEM_ICACHE_FREEZE_ICACHE_FREEZE_ENA_MASK) {
                    /* Enable freeze, set DONE bit */
                    s->regs[index] |= R_EXTMEM_ICACHE_FREEZE_ICACHE_FREEZE_DONE_MASK;
                } else {
                    /* Disable freeze, clear DONE bit */
                    s->regs[index] &= ~R_EXTMEM_ICACHE_FREEZE_ICACHE_FREEZE_DONE_MASK;
                }
                break;
            case A_EXTMEM_DCACHE_FREEZE:
                if (value & R_EXTMEM_DCACHE_FREEZE_DCACHE_FREEZE_ENA_MASK) {
                    /* Enable freeze, set DONE bit */
                    s->regs[index] |= R_EXTMEM_DCACHE_FREEZE_DCACHE_FREEZE_DONE_MASK;
                } else {
                    /* Disable freeze, clear DONE bit */
                    s->regs[index] &= ~R_EXTMEM_DCACHE_FREEZE_DCACHE_FREEZE_DONE_MASK;
                }
                break;
            case A_EXTMEM_DCACHE_SYNC_CTRL: {
                uint32_t op = (uint32_t)value &
                    (R_EXTMEM_DCACHE_SYNC_CTRL_INVALIDATE_ENA_MASK |
                     R_EXTMEM_DCACHE_SYNC_CTRL_WRITEBACK_ENA_MASK |
                     R_EXTMEM_DCACHE_SYNC_CTRL_CLEAN_ENA_MASK);
                if (op) {
                    uint32_t sync_addr = (uint32_t)s->regs[
                        ESP32S3_CACHE_REG_IDX(A_EXTMEM_DCACHE_SYNC_ADDR)];
                    uint32_t sync_size = (uint32_t)s->regs[
                        ESP32S3_CACHE_REG_IDX(A_EXTMEM_DCACHE_SYNC_SIZE)];
                    esp32s3_cache_dcache_sync(s, sync_addr, sync_size, op);
                }
                s->regs[index] = ((uint32_t)value & ~0x7u) |
                    R_EXTMEM_DCACHE_SYNC_CTRL_SYNC_DONE_MASK;
                break;
            }
            case A_EXTMEM_ICACHE_SYNC_CTRL: {
                if (value & R_EXTMEM_ICACHE_SYNC_CTRL_INVALIDATE_ENA_MASK) {
                    uint32_t sync_addr = (uint32_t)s->regs[
                        ESP32S3_CACHE_REG_IDX(A_EXTMEM_ICACHE_SYNC_ADDR)];
                    uint32_t sync_size = (uint32_t)s->regs[
                        ESP32S3_CACHE_REG_IDX(A_EXTMEM_ICACHE_SYNC_SIZE)];
                    esp32s3_cache_icache_sync(s, sync_addr, sync_size);
                }
                s->regs[index] = ((uint32_t)value & ~0x1u) |
                    R_EXTMEM_ICACHE_SYNC_CTRL_SYNC_DONE_MASK;
                break;
            }
            default:
                s->regs[index] = value;
                break;
        }
    } else if (addr >= ESP32S3_MMU_TABLE_OFFSET) {
        esp32s3_write_mmu_value(s, addr - ESP32S3_MMU_TABLE_OFFSET, value);
    }

#if CACHE_DEBUG
    info_report("[CACHE] Writing 0x%lx = %08lx, size=%i", addr, value, size);
#endif

}

static const MemoryRegionOps esp32s3_cache_ops = {
    .read =  esp32s3_cache_read,
    .write = esp32s3_cache_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static void esp32s3_cache_reset_hold(Object *obj, ResetType type)
{
    ESP32S3CacheState *s = ESP32S3_CACHE(obj);
    memset(s->regs, 0, ESP32S3_CACHE_REG_COUNT * sizeof(*s->regs));

    /* Initialize the MMU with invalid entries */
    for (int i = 0; i < ESP32S3_MMU_TABLE_ENTRY_COUNT; i++) {
        s->mmu[i].invalid = 1;
    }

    /* On reset, autoload must be set to done (ready) */
    s->regs[ESP32S3_CACHE_REG_IDX(A_EXTMEM_ICACHE_AUTOLOAD_CTRL)] = R_EXTMEM_ICACHE_AUTOLOAD_CTRL_AUTOLOAD_DONE_MASK;
    /* Same goes for the manual preload */
    s->regs[ESP32S3_CACHE_REG_IDX(A_EXTMEM_ICACHE_PRELOAD_CTRL)] = R_EXTMEM_ICACHE_PRELOAD_CTRL_PRELOAD_DONE_MASK;

    /* On reset, autoload must be set to done (ready) */
    s->regs[ESP32S3_CACHE_REG_IDX(A_EXTMEM_DCACHE_AUTOLOAD_CTRL)] = R_EXTMEM_DCACHE_AUTOLOAD_CTRL_AUTOLOAD_DONE_MASK;
    /* Same goes for the manual preload */
    s->regs[ESP32S3_CACHE_REG_IDX(A_EXTMEM_DCACHE_PRELOAD_CTRL)] = R_EXTMEM_DCACHE_PRELOAD_CTRL_PRELOAD_DONE_MASK;

    if (s->shadows_ready) {
        memset(memory_region_get_ram_ptr(&s->dcache_mr), 0, s->shadow_size);
        memset(memory_region_get_ram_ptr(&s->icache_mr), 0, s->shadow_size);
    }
}

static void esp32s3_cache_realize(DeviceState *dev, Error **errp)
{
    /* Initialize the registers */
    esp32s3_cache_reset_hold(OBJECT(dev), RESET_TYPE_COLD);
    ESP32S3CacheState *s = ESP32S3_CACHE(dev);

    /* Make sure XTS_AES was set or issue an error */
    if (s->xts_aes == NULL) {
        error_report("[CACHE] XTS_AES controller must be set!");
    }

    if (s->flash_blk != NULL) {
        /* There is no way to have a MemoryRegion bound to a block device, nor a protable way to have a MemoryRegion
        * region mmap-ed to a file (POSIX systems only). So workaround this by defining some RAM that will be filled
        * with the flash block content every time a map is requested */
        memory_region_init_ram(&s->flash_mr, OBJECT(s), "esp32s3.cache.flash_mr",
                            blk_getlength(s->flash_blk), &error_fatal);

        /* Initialize the address space that will contain the flash MemoryRegion */
        address_space_init(&s->flash_as, &s->flash_mr, "esp32s3.cache.flash_as");
    }

    if (s->psram != NULL) {
        /* Initialize the physical address space for the PSRAM, this will be referenced by the IOMMU. */
        address_space_init(&s->psram_as, &s->psram->data_mr, "esp32s3.cache.psram_as");

        /* Strict cache-coherence shadows, indexed by PSRAM physical address. */
        s->shadow_size = memory_region_size(&s->psram->data_mr);
        memory_region_init_ram(&s->dcache_mr, OBJECT(s), "esp32s3.cache.dcache_mr",
                               s->shadow_size, &error_fatal);
        memory_region_init_ram(&s->icache_mr, OBJECT(s), "esp32s3.cache.icache_mr",
                               s->shadow_size, &error_fatal);
        address_space_init(&s->dcache_as, &s->dcache_mr, "esp32s3.cache.dcache_as");
        address_space_init(&s->icache_as, &s->icache_mr, "esp32s3.cache.icache_as");
        s->shadows_ready = true;
    }
}

static void esp32s3_cache_init(Object *obj)
{
    ESP32S3CacheState *s = ESP32S3_CACHE(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    /* Since the cache I/O region and the MMU I/O region are adjacent, let's use the same MemoryRegion object
     * for both, this will simplify the machine architecture. */
    memory_region_init_io(&s->iomem, obj, &esp32s3_cache_ops, s,
                          TYPE_ESP32S3_CACHE, TYPE_ESP32S3_CACHE_IO_SIZE + ESP32S3_MMU_SIZE);

    /* The iommu region covers both external-memory windows: [0, 32MB) is the
     * data bus (DCache) and [32MB, 64MB) is the instruction bus (ICache). */
    memory_region_init_iommu(&s->iommu,
                            sizeof(s->iommu),
                            TYPE_ESP32S3_MMU_REGION,
                            OBJECT(s),
                            "esp32s3_iommu", 2 * ESP32S3_EXTMEM_REGION_SIZE);

    /* The Dcache and the Icache are aliases into their respective halves of the
     * shared MMU table so translation can tell the two buses apart. */
    memory_region_init_alias(&s->dcache, OBJECT(s), "esp32s3.dcache",
                           MEMORY_REGION(&s->iommu), 0, ESP32S3_EXTMEM_REGION_SIZE);
    memory_region_init_alias(&s->icache, OBJECT(s), "esp32s3.icache",
                           MEMORY_REGION(&s->iommu), ESP32S3_EXTMEM_REGION_SIZE,
                           ESP32S3_EXTMEM_REGION_SIZE);

    sysbus_init_mmio(sbd, &s->iomem);
}

static Property esp32s3_cache_properties[] = {
    DEFINE_PROP_BOOL("strict-cache", ESP32S3CacheState, strict_cache, true),
    DEFINE_PROP_END_OF_LIST(),
};

static void esp32s3_cache_class_init(ObjectClass *klass, void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    rc->phases.hold = esp32s3_cache_reset_hold;
    dc->realize = esp32s3_cache_realize;
    device_class_set_props(dc, esp32s3_cache_properties);
}

static const TypeInfo esp32s3_cache_info = {
    .name = TYPE_ESP32S3_CACHE,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(ESP32S3CacheState),
    .instance_init = esp32s3_cache_init,
    .class_init = esp32s3_cache_class_init
};


static uint64_t esp32s3_mmu_region_page_size(IOMMUMemoryRegion *iommu)
{
    return ESP32S3_PAGE_SIZE;
}


/**
 * @brief Function called by the virtual machine when it needs to translate a virtual address (MMU page) into a physical
 * address. Even though we use 64KB pages for the ESP32-S3, this function can still be called several times for the same
 * 64KB page since the host computer's MMU pages are most likely smaller (4KB).
 */
static IOMMUTLBEntry esp32s3_mmu_region_translate(IOMMUMemoryRegion *iommu, hwaddr addr,
                                                  IOMMUAccessFlags flag, int iommu_idx)
{
    ESP32S3CacheState *s = container_of(iommu, ESP32S3CacheState, iommu);
    const bool instruction_bus = addr >= ESP32S3_EXTMEM_REGION_SIZE;
    const hwaddr local_addr = instruction_bus ? addr - ESP32S3_EXTMEM_REGION_SIZE : addr;

    IOMMUTLBEntry ret = {
        /* Flash address space by default (most likely) */
        .target_as = &s->flash_as,
        .addr_mask = ESP32S3_PAGE_SIZE - 1,
    };

    /* Check which page is being referenced */
    const uint32_t index = local_addr / ESP32S3_PAGE_SIZE;
    const uint32_t offset = local_addr % ESP32S3_PAGE_SIZE;

    /* An invalid MMU entry must not translate to flash page 0: accesses
     * through an unmapped external-memory window fault. */
    if (index >= ESP32S3_MMU_TABLE_ENTRY_COUNT || s->mmu[index].invalid) {
        ret.translated_addr = 0;
        ret.iova = addr - offset;
        ret.perm = IOMMU_NONE;
        ret.target_as = NULL;
        return ret;
    }
    const ESP32S3MMUEntry entry = s->mmu[index];

    /* Make sure the virtual and physical addresses are both aligned on ESP32S3_PAGE_SIZE when returned to the caller */
    ret.translated_addr = (hwaddr)entry.page_number * ESP32S3_PAGE_SIZE;
    ret.iova = addr - offset;

    if (entry.type == ESP32S3_MMU_TYPE_PSRAM) {
        bool use_shadows = s->strict_cache && s->shadows_ready &&
                           ret.translated_addr < s->shadow_size;
        if (s->psram == NULL) {
            ret.target_as = &s->psram_as;
            ret.perm = IOMMU_NONE;
        } else if (use_shadows) {
            ret.target_as = instruction_bus ? &s->icache_as : &s->dcache_as;
            ret.perm = IOMMU_RW;
        } else {
            ret.target_as = &s->psram_as;
            ret.perm = IOMMU_RW;
        }
    } else {
        ret.perm = (s->flash_blk == NULL) ? IOMMU_NONE : IOMMU_RO;
    }

#if CACHE_DEBUG
    info_report("[Cache] Translate virtual address %08lx to %08lx (idx: %d, val: %x, offset: %08x)\x1b[0m\n", ret.iova, ret.translated_addr, index, entry.val, offset);
#endif
    return ret;
}

static int esp32s3_mmu_region_attrs_to_index(IOMMUMemoryRegion *iommu, MemTxAttrs attrs)
{
    return 0;
}


static int esp32s3_mmu_region_notify_flag_changed(IOMMUMemoryRegion *iommu,
                                                  IOMMUNotifierFlag old,
                                                  IOMMUNotifierFlag new,
                                                  Error **errp)
{
    return 0;
}


static void esp32s3_mmu_region_class_init(ObjectClass *klass, void *data)
{
    IOMMUMemoryRegionClass *imrc = IOMMU_MEMORY_REGION_CLASS(klass);

    imrc->translate = esp32s3_mmu_region_translate;
    imrc->attrs_to_index = esp32s3_mmu_region_attrs_to_index;
    imrc->get_min_page_size = esp32s3_mmu_region_page_size;
    imrc->notify_flag_changed = esp32s3_mmu_region_notify_flag_changed;
}

static const TypeInfo esp32s3_mmu_region_info = {
    .parent = TYPE_IOMMU_MEMORY_REGION,
    .name = TYPE_ESP32S3_MMU_REGION,
    .class_init = esp32s3_mmu_region_class_init,
};


static void esp32s3_cache_register_types(void)
{
    type_register_static(&esp32s3_cache_info);
    type_register_static(&esp32s3_mmu_region_info);
}

type_init(esp32s3_cache_register_types)
