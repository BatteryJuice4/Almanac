/*
 * nor_disk.h — a 512-byte-sector disk on NOR flash, for the FAT /data volume.
 *
 * NOR flash erases in 4 KB blocks, so rewriting one sector means rewriting its block.
 * A power cut in the middle of that would lose the other seven sectors, so every block
 * rewrite is journaled:
 *
 *   1. the new 4 KB go to the next of NOR_JOURNAL_SLOTS spare blocks (round robin);
 *   2. a record {sequence, target block, slot, CRC of the data} is appended to a log
 *      that alternates between NOR_LOG_BLOCKS blocks, one 256-byte page per record;
 *   3. the target block is erased and programmed.
 *
 * nor_disk_mount() finds the newest valid record and, if the target block does not hold
 * that slot's data, copies it again. That repairs any cut during step 3; a cut before
 * the record is complete leaves the old block untouched. Each block write is therefore
 * atomic, and writes reach flash in the order FatFs issues them.
 *
 * Writes are cached one block at a time and reach flash when FatFs moves to another
 * block or syncs (f_close, f_sync, unmount), or when nor_disk_sync() is called.
 *
 * Wear: each block rewrite costs two erases (journal slot and target) plus 1/16 of a log
 * erase. The W25Q128JV is rated for 100,000 erase cycles per block (datasheet §1); the
 * busiest FAT block is rewritten about twice per saved file, so ~50,000 saves of the same
 * folder. Spreading wear further is a later improvement.
 *
 * One instance (the device has one internal data volume). No allocation; about 4.3 KB
 * of static buffers.
 */
#ifndef PDA_DRV_NOR_DISK_H
#define PDA_DRV_NOR_DISK_H

#include <stdbool.h>
#include <stdint.h>

#include "drivers/fat_vol.h"

#define NOR_BLOCK         4096u
#define NOR_PAGE          256u
#define NOR_JOURNAL_SLOTS 8u
#define NOR_LOG_BLOCKS    2u
#define NOR_RESERVED      (NOR_JOURNAL_SLOTS + NOR_LOG_BLOCKS)

/* The flash region, in bytes from its start. Erase takes one NOR_BLOCK-aligned block;
 * program takes whole NOR_PAGE-aligned pages. */
typedef struct {
    void *ctx;
    bool (*read)(void *ctx, uint32_t off, void *buf, uint32_t len);
    bool (*erase)(void *ctx, uint32_t off);
    bool (*program)(void *ctx, uint32_t off, const void *buf, uint32_t len);
    uint32_t blocks; /* erase blocks in the region, including NOR_RESERVED */
} nor_flash_t;

/* Recovers an interrupted write and returns the disk for fat_vol (sector count set),
 * or NULL on a flash error or a region too small. `f` must stay valid. */
const fat_blk_t *nor_disk_mount(const nor_flash_t *f);
/* Writes the cached block to flash. */
bool nor_disk_sync(void);
/* Read and write the disk directly (USB mass storage), as fat_vol does. */
bool nor_disk_read(uint32_t lba, uint8_t *buf, uint32_t count);
bool nor_disk_write(uint32_t lba, const uint8_t *buf, uint32_t count);
uint32_t nor_disk_sectors(void);

#endif /* PDA_DRV_NOR_DISK_H */
