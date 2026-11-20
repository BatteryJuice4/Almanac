/*
 * fat_vol.h — the /sd volume: FAT12/16/32 and exFAT (FatFs R0.15a) on any block device.
 *
 * Used by the firmware (over the SD card driver, board/sd_pico.c), the simulator (over a
 * disk image, --sd-image) and the host tests. Functions mirror hal_fs_* and return the
 * same HAL_FS_* codes; paths are inside the volume ("/memo/a.md", "" = root). Handles
 * are small integers from fixed pools. The caller serialises calls (one lock around the
 * whole storage HAL), because FatFs is built without its own locking.
 *
 * Unlike LittleFS, FAT cannot replace a file atomically: fat_vol_rename() over an
 * existing file removes the target first, so a power cut between the two steps loses
 * the old file (the new one survives under its temporary name). The OS keeps its own
 * data on /flash; /sd is for files the user copies on and off.
 */
#ifndef PDA_DRV_FAT_VOL_H
#define PDA_DRV_FAT_VOL_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"

typedef struct {
    void *ctx;
    bool (*read)(void *ctx, uint32_t lba, uint8_t *buf, uint32_t count);
    bool (*write)(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t count);
    bool (*sync)(void *ctx);
    uint32_t sectors; /* 512-byte sectors */
} fat_blk_t;

#define FAT_VOL_FILES 3
#define FAT_VOL_DIRS  2

/* Mounts the FAT or exFAT file system on `blk` (which must stay valid while mounted).
 * HAL_FS_ENOVOL if the device holds none. */
int fat_vol_mount(const fat_blk_t *blk);
/* Closes open handles (flushing them) and unmounts. */
void fat_vol_unmount(void);
/* The card is gone: forgets everything without any I/O. Open handles fail with
 * HAL_FS_ENOVOL until closed. */
void fat_vol_eject(void);
bool fat_vol_mounted(void);
/* Open file and directory handles (the board powers the card down when none). */
int fat_vol_open_count(void);
/* Free space in KB, or a negative HAL_FS_* code. */
int64_t fat_vol_free_kb(void);

#ifdef PDA_FAT_MKFS
/* Creates a fresh file system on `blk` (host builds only): FAT12/16/32 by size, or
 * exFAT if `exfat`. */
int fat_vol_format(const fat_blk_t *blk, bool exfat);
#endif

int fat_vol_open(const char *path, unsigned mode);
int fat_vol_read(int fd, void *buf, int len);
int fat_vol_write(int fd, const void *buf, int len);
int fat_vol_close(int fd);
int fat_vol_remove(const char *path);
int fat_vol_rename(const char *from, const char *to);
int fat_vol_mkdir(const char *path);
int fat_vol_stat(const char *path, hal_fs_entry_t *out);
int fat_vol_dir_open(const char *path);
int fat_vol_dir_read(int dh, hal_fs_entry_t *out);
void fat_vol_dir_close(int dh);

#endif /* PDA_DRV_FAT_VOL_H */
