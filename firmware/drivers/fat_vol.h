/*
 * fat_vol.h — FAT12/16/32 and exFAT volumes (FatFs R0.16) on block devices.
 *
 * One volume today, FAT_VOL_SD: the microSD card (drivers/card_sd.c; a disk image in the
 * simulator with --sd-image; a RAM card in the host tests). It holds the user's data
 * and installed apps (os/fs.h). The volume number is kept in the API so another can be
 * added by raising FAT_VOL_COUNT and FF_VOLUMES.
 *
 * Functions mirror hal_fs_* and return the same HAL_FS_* codes; paths are inside the
 * volume ("/memo/a.md", "" = root). File and directory handles come from fixed pools;
 * a handle remembers its volume. The caller serialises calls
 * (one lock around the whole storage HAL), because FatFs is built without locking.
 *
 * Replacing a file: FAT has no atomic rename-over, so fat_vol_rename() onto an existing
 * file renames the source to "<to>#", removes the old file, then renames "<to>#" to
 * <to>. A power cut can leave "<to>#" behind; opening or stat-ing <to> then finishes
 * the job, so readers see the old file or the new one, never neither.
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

enum { FAT_VOL_SD = 0, FAT_VOL_COUNT = 1 };

#define FAT_VOL_FILES 6
#define FAT_VOL_DIRS  3

/* Mounts the FAT or exFAT file system on `blk` (which must stay valid while mounted).
 * HAL_FS_ENOVOL if the device holds none. */
int fat_vol_mount(int vol, const fat_blk_t *blk);
/* Closes open handles (flushing them) and unmounts. */
void fat_vol_unmount(int vol);
/* The device is gone: forgets everything without any I/O. Open handles fail with
 * HAL_FS_ENOVOL until closed. */
void fat_vol_eject(int vol);
bool fat_vol_mounted(int vol);
/* Open file and directory handles on `vol` (the board powers the card down when none). */
int fat_vol_open_count(int vol);
/* The volume a file or directory handle belongs to, or -1. */
int fat_vol_handle_vol(int h, bool dir);
/* Free space in KB, or a negative HAL_FS_* code. */
int64_t fat_vol_free_kb(int vol);

#ifdef PDA_FAT_MKFS
/* Creates a fresh file system on `blk` (host builds: test cards and simulator images):
 * exFAT if `exfat`, else FAT12/16/32 by size. `cluster` is the cluster size in bytes
 * (0: FatFs picks). `label` names the volume (NULL: none). */
int fat_vol_format(int vol, const fat_blk_t *blk, bool exfat, uint32_t cluster, const char *label);
#endif

int fat_vol_open(int vol, const char *path, unsigned mode);
int fat_vol_read(int fd, void *buf, int len);
int fat_vol_write(int fd, const void *buf, int len);
int fat_vol_close(int fd);
int32_t fat_vol_seek(int fd, uint32_t offset); /* clamped to the file's end */
int fat_vol_truncate(int vol, const char *path, uint32_t size); /* never grows it */
int fat_vol_remove(int vol, const char *path);
int fat_vol_space(int vol, uint32_t *total_kb, uint32_t *free_kb);
int fat_vol_rename(int vol, const char *from, const char *to);
int fat_vol_mkdir(int vol, const char *path);
int fat_vol_stat(int vol, const char *path, hal_fs_entry_t *out);
int fat_vol_dir_open(int vol, const char *path);
int fat_vol_dir_read(int dh, hal_fs_entry_t *out);
void fat_vol_dir_close(int dh);

#endif /* PDA_DRV_FAT_VOL_H */
