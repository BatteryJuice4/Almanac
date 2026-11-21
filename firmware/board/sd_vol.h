/*
 * sd_vol.h — the microSD card on the RP2350 (board/sd_pico.c): power, detection and
 * mounting for the /sd volume. Internal to the board's storage HAL (fs_lfs.c); every
 * function except sd_vol_init() is called with the storage lock held.
 */
#ifndef PDA_BOARD_SD_VOL_H
#define PDA_BOARD_SD_VOL_H

#include <stdbool.h>
#include <stdint.h>

/* Pins to their parked (unpowered) state; reads the card-detect switch. */
void sd_vol_init(void);
/* Card in the socket and not known to be unusable. */
bool sd_vol_available(void);
/*
 * Before each /sd operation: notices a removed card, and powers up, initialises and
 * mounts an inserted one. 0, or a negative HAL_FS_* code (HAL_FS_ENOVOL: no usable card).
 */
int sd_vol_begin(void);
/* After each /sd operation: with no handles open, the card powers down after a while. */
void sd_vol_end(void);
/* Unmounts and powers down now (before deep sleep). */
void sd_vol_power_off(void);

/*
 * USB sync: share = true unmounts the FAT volume, powers the card and keeps it powered
 * for block I/O by the computer (sd_vol_begin() then fails with HAL_FS_ENOVOL).
 * share = false writes back and lets the card mount (or power down) as usual.
 * 0, or HAL_FS_ENOVOL if there is no usable card.
 */
int sd_vol_share(bool share);
/* Sector I/O while shared; false if not shared, the card is gone, or it failed. */
bool sd_vol_block_io(bool write, uint32_t lba, void *buf, uint32_t count);
bool sd_vol_block_sync(void);
uint32_t sd_vol_sectors(void); /* 0 while unknown */
bool sd_vol_card_in(void);     /* the card-detect switch alone */

/* The storage lock, for the idle timer (fs_lfs.c). */
bool fs_board_try_lock(void);
void fs_board_lock(void);
void fs_board_unlock(void);

#endif /* PDA_BOARD_SD_VOL_H */
