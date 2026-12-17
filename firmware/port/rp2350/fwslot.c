/*
 * fwslot.c — the RP2350's two firmware slots (hal/port.h "Firmware updates"; HAL_VERSION 6).
 *
 * UNTESTED ON HARDWARE. The flash holds a partition table (partitions.json, written once by
 * tools/flash.sh) with two slots, A and B, linked as an A/B pair. The boot ROM maps the slot
 * it started from to XIP_BASE, so the firmware runs from either without change. An update:
 *   - the slot to write is the other one of the A/B pair, the one not running;
 *   - it is written with flash_range_*() at its physical offsets, and read back through the
 *     XIP alias that is not translated (XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE);
 *   - rom_reboot(FLASH_UPDATE) starts it. Every image is built "try before you buy"
 *     (port.cmake: PICO_CRT0_IMAGE_TYPE_TBYB): it runs only from a flash-update start, with
 *     the boot ROM's watchdog running, until it calls rom_explicit_buy(). Without that the
 *     watchdog restarts the chip in the old slot (RP2350 datasheet, "Try before you buy").
 * The images' version (MAJOR 1, MINOR = the build number) makes the newer one the boot ROM's
 * choice at a normal start once bought; so after a downgrade is kept, the OS erases the newer
 * image's first sector in the other slot (os/fwupd.c), or the next start would go back to it.
 *
 * Without a partition table (a board flashed before 2026-12-17, or `picotool erase`) there is
 * no second slot: port_fw_slot() says 0 and updates come over USB only.
 */
#include <string.h>

#include "pico.h" /* first: the boot ROM's headers count on it */
#include "boot/picobin.h"
#include "hal.h"
#include "hardware/flash.h"
#include "hardware/regs/addressmap.h"
#include "pico/bootrom.h"
#include "pico/flash.h"
#include "port.h"
#include "rp2350.h"

#define TAG "fwslot"

/* The boot ROM's work area (partition table, a sector when buying): SRAM, not PSRAM, which
 * shares the flash's bus and is out of reach while the ROM works the flash. */
static __attribute__((aligned(4))) uint8_t s_work[4096];
static uint32_t s_start, s_size; /* the other slot: physical offset, bytes */
static bool s_looked;

static void look(void)
{
    if (s_looked) {
        return;
    }
    s_looked = true;
    /* The other slot of partitions.json's A/B pair (A is 0, B is 1), whichever version it
     * holds: after a downgrade the newer image there is the one to erase (fwupd.c). */
    boot_info_t bi;
    uint32_t info[3];
    rom_flash_flush_cache();
    if (!rom_get_boot_info(&bi) || bi.partition < 0 || bi.partition > 1 ||
        rom_load_partition_table(s_work, sizeof(s_work), false) != BOOTROM_OK) {
        LOG_I(TAG, "no second slot (no partition table): updates over USB only");
        return;
    }
    int other = bi.partition ^ 1;
    const uint32_t want = PT_INFO_PARTITION_LOCATION_AND_FLAGS | PT_INFO_SINGLE_PARTITION;
    int rc = rom_get_partition_table_info(info, 3, want | ((uint32_t)other << 24));
    if (rc != 3 || info[0] != want) {
        LOG_W(TAG, "slot %d isn't in the partition table (%d): no updates", other, rc);
        return;
    }
    uint32_t first = (info[1] & PICOBIN_PARTITION_LOCATION_FIRST_SECTOR_BITS) >>
                     PICOBIN_PARTITION_LOCATION_FIRST_SECTOR_LSB;
    uint32_t last = (info[1] & PICOBIN_PARTITION_LOCATION_LAST_SECTOR_BITS) >>
                    PICOBIN_PARTITION_LOCATION_LAST_SECTOR_LSB;
    if (last < first) {
        return;
    }
    s_start = first * FLASH_SECTOR_SIZE;
    s_size = (last + 1 - first) * FLASH_SECTOR_SIZE;
    LOG_I(TAG, "running from slot %d; the other at 0x%06lx, %lu KB", bi.partition,
          (unsigned long)s_start, (unsigned long)(s_size / 1024));
}

uint32_t port_fw_slot(void)
{
    look();
    return s_size;
}

bool port_fw_trial(void)
{
    boot_info_t bi;
    return rom_get_last_boot_type() == BOOT_TYPE_FLASH_UPDATE && rom_get_boot_info(&bi) &&
           (bi.tbyb_and_update_info & BOOT_TBYB_AND_UPDATE_FLAG_BUY_PENDING);
}

typedef struct {
    uint32_t offset;
    const void *data;
    size_t size;
} op_t;

static void do_erase(void *p)
{
    op_t *op = p;
    flash_range_erase(op->offset, op->size);
}

static void do_program(void *p)
{
    op_t *op = p;
    flash_range_program(op->offset, op->data, op->size);
}

static bool inside(uint32_t off, size_t n, uint32_t unit)
{
    look();
    return s_size && off % unit == 0 && n % unit == 0 && off <= s_size && n <= s_size - off;
}

bool port_fw_erase(uint32_t off, size_t n)
{
    if (!inside(off, n, FLASH_SECTOR_SIZE)) {
        return false;
    }
    op_t op = {s_start + off, NULL, n};
    return flash_safe_execute(do_erase, &op, UINT32_MAX) == PICO_OK;
}

bool port_fw_write(uint32_t off, const void *buf, size_t n)
{
    if (!inside(off, n, FLASH_PAGE_SIZE)) {
        return false;
    }
    /* A page at a time through SRAM: the caller's buffer may be in PSRAM, which can't be read
     * while the flash is being written. */
    static __attribute__((aligned(4))) uint8_t page[FLASH_PAGE_SIZE];
    for (size_t done = 0; done < n; done += FLASH_PAGE_SIZE) {
        memcpy(page, (const uint8_t *)buf + done, FLASH_PAGE_SIZE);
        op_t op = {s_start + off + (uint32_t)done, page, FLASH_PAGE_SIZE};
        if (flash_safe_execute(do_program, &op, UINT32_MAX) != PICO_OK) {
            return false;
        }
    }
    return true;
}

void port_fw_read(uint32_t off, void *buf, size_t n)
{
    if (!inside(off, 0, 1) || n > s_size - off) {
        memset(buf, 0xFF, n);
        return;
    }
    memcpy(buf, (const uint8_t *)(XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE + s_start + off), n);
}

uint32_t fwslot_start_address(void)
{
    look();
    return s_size ? XIP_BASE + s_start : 0;
}

bool port_fw_keep(void)
{
    int rc = rom_explicit_buy(s_work, sizeof(s_work));
    if (rc) {
        LOG_W(TAG, "keeping the new version failed (%d)", rc);
    }
    return rc == 0;
}
