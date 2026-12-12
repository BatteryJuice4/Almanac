/*
 * card.h — the card of the /sd volume (drivers/card_sd.c, or hal/absent/card.c): power,
 * detection and mounting. Used by the storage HAL (drivers/fs_flash.c) only; every
 * function except sd_vol_init() is called with the storage lock held.
 */
#ifndef PDA_CARD_H
#define PDA_CARD_H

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

/* ---- drivers/fs_flash.c, which keeps both volumes behind one lock ------------------------ */

/* The storage lock, for the card's idle timer. */
bool card_trylock(void);
void card_unlock(void);

/* The card for the computer, over USB (the port's usb.c): the functions above, locked. */
int card_share(bool share);
bool card_io(bool write, uint32_t lba, void *buf, uint32_t count);
bool card_sync(void);
uint32_t card_sectors(void);
bool card_in_socket(void); /* the card-detect switch (no lock, no I/O) */

#endif /* PDA_CARD_H */
