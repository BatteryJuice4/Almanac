/*
 * fs_lfs.c — storage HAL for the RP2350: LittleFS in the top of the QSPI flash.
 *
 * UNTESTED ON HARDWARE (no board available yet). Built against pico-sdk 2.3.1
 * hardware_flash / pico_flash and littlefs v2.11.3.
 *
 * Layout: the last FS_SIZE bytes of flash hold the file system; firmware sits below.
 * Reads go through the XIP window; erase/program run in flash_safe_execute(), which parks
 * the other core and disables interrupts for the duration (an erase of one 4 KB sector
 * takes ~45 ms typical per the W25Q datasheet, so writes are batched by the OS).
 *
 * No allocation: LFS_NO_MALLOC is defined, and every buffer (caches, lookahead, per-file
 * caches) is static. The UI task and the serial console both use the file system, so
 * every HAL call holds one static SDK mutex (FreeRTOS-aware via PICO_SYNC_INTEROP).
 *
 * Below it, PDA_DATA_SIZE bytes hold /data: the user's files in a FAT partition
 * (drivers/fat_vol.c over drivers/nor_disk.c), so USB sync can show them to a PC as a
 * drive. Formatted on first boot. While shared over USB (fs_board_share_data), /data is
 * unmounted here and only the USB code touches it.
 *
 * The /sd volume (FAT/exFAT on the microSD card) is drivers/fat_vol.c over board/sd_pico.c.
 * FAT handles (both volumes) are offset by FAT_FD_BASE so one handle space covers all
 * three volumes, and the same lock serialises everything.
 */
#include <stdio.h>
#include <string.h>

#include "hardware/flash.h"
#include "hardware/regs/addressmap.h"
#include "pico/flash.h"
#include "pico/mutex.h"

#include "drivers/fat_vol.h"
#include "drivers/nor_disk.h"
#include "hal.h"
#include "board.h"
#include "lfs.h"
#include "sd_vol.h"

#define TAG "fs"

/* Pico 2 W (4 MB): 2 MB firmware, 1 MB /data, 1 MB LittleFS.
 * Rev 1 (16 MB W25Q128): 4 MB firmware, 8 MB /data, 4 MB LittleFS. */
#if PICO_FLASH_SIZE_BYTES >= (16u * 1024u * 1024u)
#define FS_DEFAULT_SIZE   (4u * 1024u * 1024u)
#define DATA_DEFAULT_SIZE (8u * 1024u * 1024u)
#define DATA_CLUSTER      2048u
#else
#define FS_DEFAULT_SIZE   (1024u * 1024u)
#define DATA_DEFAULT_SIZE (1024u * 1024u)
#define DATA_CLUSTER      1024u
#endif
#ifndef PDA_FS_SIZE
#define PDA_FS_SIZE FS_DEFAULT_SIZE
#endif
#ifndef PDA_DATA_SIZE
#define PDA_DATA_SIZE DATA_DEFAULT_SIZE
#endif
#define FS_OFFSET   (PICO_FLASH_SIZE_BYTES - PDA_FS_SIZE)
#define DATA_OFFSET (FS_OFFSET - PDA_DATA_SIZE)
#define DATA_LABEL  "PICOPDA"

#define CACHE_SIZE FLASH_PAGE_SIZE
#define LOOKAHEAD  32
#define MAX_FILES  4
#define MAX_DIRS   2
#define FAT_FD_BASE 16 /* /sd and /data handles: FAT_FD_BASE + fat_vol handle */

extern char __flash_binary_end; /* linker symbol: end of the firmware image */

static lfs_t s_lfs;
static bool s_mounted;
static uint8_t s_read_buf[CACHE_SIZE];
static uint8_t s_prog_buf[CACHE_SIZE];
static uint8_t s_lookahead[LOOKAHEAD] __attribute__((aligned(4)));

typedef struct {
    bool used;
    lfs_file_t file;
    struct lfs_file_config cfg;
    uint8_t cache[CACHE_SIZE];
} file_slot_t;

static file_slot_t s_files[MAX_FILES];

typedef struct {
    bool used;
    lfs_dir_t dir;
} dir_slot_t;

static dir_slot_t s_dirs[MAX_DIRS];

/* ---- Block device ---------------------------------------------------------------------- */

static int bd_read(const struct lfs_config *c, lfs_block_t block, lfs_off_t off, void *buf,
                   lfs_size_t size)
{
    const uint8_t *src = (const uint8_t *)(XIP_BASE + FS_OFFSET + block * c->block_size + off);
    memcpy(buf, src, size);
    return LFS_ERR_OK;
}

typedef struct {
    uint32_t offset;
    const void *data;
    size_t size;
} flash_op_t;

static void do_program(void *p)
{
    flash_op_t *op = p;
    flash_range_program(op->offset, op->data, op->size);
}

static void do_erase(void *p)
{
    flash_op_t *op = p;
    flash_range_erase(op->offset, op->size);
}

static int bd_prog(const struct lfs_config *c, lfs_block_t block, lfs_off_t off,
                   const void *buf, lfs_size_t size)
{
    flash_op_t op = {FS_OFFSET + block * c->block_size + off, buf, size};
    return flash_safe_execute(do_program, &op, UINT32_MAX) == PICO_OK ? LFS_ERR_OK
                                                                        : LFS_ERR_IO;
}

static int bd_erase(const struct lfs_config *c, lfs_block_t block)
{
    flash_op_t op = {FS_OFFSET + block * c->block_size, NULL, c->block_size};
    return flash_safe_execute(do_erase, &op, UINT32_MAX) == PICO_OK ? LFS_ERR_OK : LFS_ERR_IO;
}

static int bd_sync(const struct lfs_config *c)
{
    (void)c;
    return LFS_ERR_OK; /* programs are synchronous */
}

static const struct lfs_config s_cfg = {
    .read = bd_read,
    .prog = bd_prog,
    .erase = bd_erase,
    .sync = bd_sync,
    .read_size = 1,
    .prog_size = FLASH_PAGE_SIZE,
    .block_size = FLASH_SECTOR_SIZE,
    .block_count = PDA_FS_SIZE / FLASH_SECTOR_SIZE,
    .block_cycles = 500,
    .cache_size = CACHE_SIZE,
    .lookahead_size = LOOKAHEAD,
    .read_buffer = s_read_buf,
    .prog_buffer = s_prog_buf,
    .lookahead_buffer = s_lookahead,
    .name_max = HAL_FS_NAME_MAX - 1,
};

/* ---- HAL ------------------------------------------------------------------------------- */

static int map_err(int e)
{
    switch (e) {
    case LFS_ERR_OK:
        return 0;
    case LFS_ERR_NOENT:
    case LFS_ERR_NOTDIR:
        return HAL_FS_ENOENT;
    case LFS_ERR_EXIST:
    case LFS_ERR_NOTEMPTY:
        return HAL_FS_EEXIST;
    case LFS_ERR_NOSPC:
        return HAL_FS_ENOSPC;
    case LFS_ERR_INVAL:
    case LFS_ERR_NAMETOOLONG:
    case LFS_ERR_ISDIR:
        return HAL_FS_EINVAL;
    default:
        return e < 0 ? HAL_FS_EIO : e;
    }
}

/* Strips "/flash" and returns the LittleFS path, or NULL for other volumes. */
static const char *lfs_path(const char *path, int *err)
{
    if (!path || strncmp(path, "/flash", 6) != 0 || (path[6] != '/' && path[6] != '\0')) {
        *err = HAL_FS_EINVAL;
        return NULL;
    }
    if (!s_mounted) {
        *err = HAL_FS_ENOVOL;
        return NULL;
    }
    return path[6] ? path + 6 : "/";
}

static bool s_overlap; /* firmware too big: nothing is mounted */

static void fs_init(void)
{
    if ((uintptr_t)&__flash_binary_end - XIP_BASE > DATA_OFFSET) {
        LOG_E(TAG, "firmware (%u bytes) overlaps the file systems at 0x%x; not mounting",
              (unsigned)((uintptr_t)&__flash_binary_end - XIP_BASE), (unsigned)DATA_OFFSET);
        s_overlap = true;
        return;
    }
    int rc = lfs_mount(&s_lfs, &s_cfg);
    if (rc != LFS_ERR_OK) {
        LOG_W(TAG, "no file system in flash (%d); formatting %u KB", rc, PDA_FS_SIZE / 1024);
        rc = lfs_format(&s_lfs, &s_cfg);
        if (rc == LFS_ERR_OK) {
            rc = lfs_mount(&s_lfs, &s_cfg);
        }
    }
    s_mounted = rc == LFS_ERR_OK;
    if (s_mounted) {
        LOG_I(TAG, "flash mounted: %ld of %u blocks used", (long)lfs_fs_size(&s_lfs),
              (unsigned)s_cfg.block_count);
    } else {
        LOG_E(TAG, "flash mount failed (%d)", rc);
    }
}


static int fs_open(const char *path, unsigned mode)
{
    int err;
    const char *p = lfs_path(path, &err);
    if (!p) {
        return err;
    }
    int fd = 0;
    while (fd < MAX_FILES && s_files[fd].used) {
        fd++;
    }
    if (fd == MAX_FILES) {
        return HAL_FS_EMFILE;
    }
    file_slot_t *s = &s_files[fd];
    memset(&s->cfg, 0, sizeof(s->cfg));
    s->cfg.buffer = s->cache;
    int flags = (mode & HAL_FS_WRITE) ? (LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) : LFS_O_RDONLY;
    int rc = lfs_file_opencfg(&s_lfs, &s->file, p, flags, &s->cfg);
    if (rc < 0) {
        return map_err(rc);
    }
    s->used = true;
    return fd;
}

static file_slot_t *slot(int fd)
{
    return (fd >= 0 && fd < MAX_FILES && s_files[fd].used) ? &s_files[fd] : NULL;
}

static int fs_read(int fd, void *buf, int len)
{
    file_slot_t *s = slot(fd);
    if (!s || len < 0) {
        return HAL_FS_EINVAL;
    }
    return map_err((int)lfs_file_read(&s_lfs, &s->file, buf, (lfs_size_t)len));
}

static int fs_write(int fd, const void *buf, int len)
{
    file_slot_t *s = slot(fd);
    if (!s || len < 0) {
        return HAL_FS_EINVAL;
    }
    return map_err((int)lfs_file_write(&s_lfs, &s->file, buf, (lfs_size_t)len));
}

static int fs_close(int fd)
{
    file_slot_t *s = slot(fd);
    if (!s) {
        return HAL_FS_EINVAL;
    }
    s->used = false;
    return map_err(lfs_file_close(&s_lfs, &s->file));
}

static int fs_remove(const char *path)
{
    int err;
    const char *p = lfs_path(path, &err);
    return p ? map_err(lfs_remove(&s_lfs, p)) : err;
}

static int fs_rename(const char *from, const char *to)
{
    int err;
    const char *a = lfs_path(from, &err);
    if (!a) {
        return err;
    }
    const char *b = lfs_path(to, &err);
    return b ? map_err(lfs_rename(&s_lfs, a, b)) : err;
}

static int fs_mkdir(const char *path)
{
    int err;
    const char *p = lfs_path(path, &err);
    return p ? map_err(lfs_mkdir(&s_lfs, p)) : err;
}

static int fs_stat(const char *path, hal_fs_entry_t *out)
{
    int err;
    const char *p = lfs_path(path, &err);
    if (!p) {
        return err;
    }
    struct lfs_info info;
    int rc = lfs_stat(&s_lfs, p, &info);
    if (rc < 0) {
        return map_err(rc);
    }
    snprintf(out->name, sizeof(out->name), "%.63s", info.name);
    out->is_dir = info.type == LFS_TYPE_DIR;
    out->size = info.size;
    return 0;
}

static int fs_dir_open(const char *path)
{
    int err;
    const char *p = lfs_path(path, &err);
    if (!p) {
        return err;
    }
    int dh = 0;
    while (dh < MAX_DIRS && s_dirs[dh].used) {
        dh++;
    }
    if (dh == MAX_DIRS) {
        return HAL_FS_EMFILE;
    }
    int rc = lfs_dir_open(&s_lfs, &s_dirs[dh].dir, p);
    if (rc < 0) {
        return map_err(rc);
    }
    s_dirs[dh].used = true;
    return dh;
}

static int fs_dir_read(int dh, hal_fs_entry_t *out)
{
    if (dh < 0 || dh >= MAX_DIRS || !s_dirs[dh].used) {
        return HAL_FS_EINVAL;
    }
    struct lfs_info info;
    for (;;) {
        int rc = lfs_dir_read(&s_lfs, &s_dirs[dh].dir, &info);
        if (rc <= 0) {
            return map_err(rc);
        }
        if (strcmp(info.name, ".") == 0 || strcmp(info.name, "..") == 0) {
            continue;
        }
        snprintf(out->name, sizeof(out->name), "%.63s", info.name);
        out->is_dir = info.type == LFS_TYPE_DIR;
        out->size = info.size;
        return 1;
    }
}

static void fs_dir_close(int dh)
{
    if (dh >= 0 && dh < MAX_DIRS && s_dirs[dh].used) {
        lfs_dir_close(&s_lfs, &s_dirs[dh].dir);
        s_dirs[dh].used = false;
    }
}

/* ---- Locked entry points --------------------------------------------------------------- */

auto_init_mutex(s_mutex);

static void lock(void)
{
    mutex_enter_blocking(&s_mutex);
}

static void unlock(void)
{
    mutex_exit(&s_mutex);
}

bool fs_board_try_lock(void)
{
    uint32_t owner;
    return mutex_try_enter(&s_mutex, &owner);
}

void fs_board_lock(void)
{
    lock();
}

void fs_board_unlock(void)
{
    unlock();
}


/* ---- /data: FAT on internal flash ------------------------------------------------------ */

static bool nor_read(void *ctx, uint32_t off, void *buf, uint32_t len)
{
    memcpy(buf, (const void *)(XIP_BASE + DATA_OFFSET + off), len);
    return true;
}

static bool nor_erase(void *ctx, uint32_t off)
{
    flash_op_t op = {DATA_OFFSET + off, NULL, FLASH_SECTOR_SIZE};
    return flash_safe_execute(do_erase, &op, UINT32_MAX) == PICO_OK;
}

static bool nor_program(void *ctx, uint32_t off, const void *buf, uint32_t len)
{
    flash_op_t op = {DATA_OFFSET + off, buf, len};
    return flash_safe_execute(do_program, &op, UINT32_MAX) == PICO_OK;
}

static const nor_flash_t s_nor = {NULL, nor_read, nor_erase, nor_program,
                                  PDA_DATA_SIZE / NOR_BLOCK};
static const fat_blk_t *s_data_blk;
static bool s_data_shared;

/* True if sector 0 holds no boot record at all (fresh flash): safe to format. */
static bool data_blank(void)
{
    uint8_t sig[2];
    nor_read(NULL, 510, sig, 2);
    return !(sig[0] == 0x55 && sig[1] == 0xAA);
}

static void data_mount(void)
{
    s_data_blk = nor_disk_mount(&s_nor);
    if (!s_data_blk) {
        LOG_E(TAG, "data: flash error");
        return;
    }
    int rc = fat_vol_mount(FAT_VOL_DATA, s_data_blk);
    if (rc == HAL_FS_ENOVOL && data_blank()) {
        LOG_W(TAG, "data: formatting %u KB", (unsigned)(s_data_blk->sectors / 2));
        rc = fat_vol_format(FAT_VOL_DATA, s_data_blk, false, DATA_CLUSTER, DATA_LABEL);
        if (rc == 0) {
            rc = fat_vol_mount(FAT_VOL_DATA, s_data_blk);
        }
    }
    if (rc < 0) {
        /* Not formatted over: a PC may have put another file system there. */
        LOG_E(TAG, "data: cannot mount (%d)", rc);
    }
}

void fs_board_share_data(bool share)
{
    lock();
    if (share && !s_data_shared) {
        fat_vol_unmount(FAT_VOL_DATA); /* closes handles, writes the cache */
        s_data_shared = true;
        LOG_I(TAG, "data: shared over USB");
    } else if (!share && s_data_shared) {
        nor_disk_sync();
        s_data_shared = false;
        if (!s_overlap) {
            data_mount(); /* rescans what the PC changed */
        }
        LOG_I(TAG, "data: back on the device");
    }
    unlock();
}

bool fs_board_data_io(bool write, uint32_t lba, void *buf, uint32_t count)
{
    lock();
    bool ok = s_data_shared && s_data_blk &&
              (write ? nor_disk_write(lba, buf, count) : nor_disk_read(lba, buf, count));
    unlock();
    return ok;
}

bool fs_board_data_sync(void)
{
    lock();
    bool ok = s_data_shared && nor_disk_sync();
    unlock();
    return ok;
}

uint32_t fs_board_data_sectors(void)
{
    return s_data_blk ? s_data_blk->sectors : 0;
}

/* ---- Routing --------------------------------------------------------------------------- */

typedef enum { V_NONE, V_FLASH, V_DATA, V_SD } vol_kind_t;

static bool has_prefix(const char *path, const char *vol)
{
    size_t n = strlen(vol);
    return path && strncmp(path, vol, n) == 0 && (path[n] == '/' || path[n] == '\0');
}

/* The volume of `path`; *rel is the path inside it ("" for the root) for FAT volumes. */
static vol_kind_t route(const char *path, const char **rel)
{
    if (has_prefix(path, "/sd")) {
        *rel = path + 3;
        return V_SD;
    }
    if (has_prefix(path, "/data")) {
        *rel = path + 5;
        return V_DATA;
    }
    *rel = path;
    return has_prefix(path, "/flash") ? V_FLASH : V_NONE;
}

static bool is_fat_fd(int fd)
{
    return fd >= FAT_FD_BASE;
}

static int fat_handle(int rc)
{
    return rc < 0 ? rc : rc + FAT_FD_BASE;
}

/* Runs `expr` on a FAT volume: the SD card between sd_vol_begin() and sd_vol_end();
 * /data directly. */
#define ON_FAT(kind, rc, expr)                                                                 \
    do {                                                                                       \
        if ((kind) == V_SD) {                                                                  \
            rc = sd_vol_begin();                                                               \
            if (rc == 0) {                                                                     \
                rc = (expr);                                                                   \
            }                                                                                  \
            sd_vol_end();                                                                      \
        } else {                                                                               \
            rc = (expr);                                                                       \
        }                                                                                      \
    } while (0)

static vol_kind_t fd_kind(int fd, bool dir)
{
    return fat_vol_handle_vol(fd - FAT_FD_BASE, dir) == FAT_VOL_SD ? V_SD : V_DATA;
}

static int fat_of(vol_kind_t k)
{
    return k == V_SD ? FAT_VOL_SD : FAT_VOL_DATA;
}

bool hal_fs_mounted(const char *volume)
{
    if (strcmp(volume, "/sd") == 0) {
        return sd_vol_available();
    }
    if (strcmp(volume, "/data") == 0) {
        return fat_vol_mounted(FAT_VOL_DATA);
    }
    return strcmp(volume, "/flash") == 0 && s_mounted;
}

int hal_fs_open(const char *path, unsigned mode)
{
    lock();
    int rc;
    const char *rel;
    vol_kind_t k = route(path, &rel);
    if (k == V_SD || k == V_DATA) {
        ON_FAT(k, rc, fat_handle(fat_vol_open(fat_of(k), rel, mode)));
    } else {
        rc = fs_open(path, mode);
    }
    unlock();
    return rc;
}

int hal_fs_read(int fd, void *buf, int len)
{
    lock();
    int rc;
    if (is_fat_fd(fd)) {
        vol_kind_t k = fd_kind(fd, false);
        ON_FAT(k, rc, fat_vol_read(fd - FAT_FD_BASE, buf, len));
        if (rc == HAL_FS_ENOVOL) {
            rc = fat_vol_read(fd - FAT_FD_BASE, buf, len); /* EINVAL for a bad handle */
        }
    } else {
        rc = fs_read(fd, buf, len);
    }
    unlock();
    return rc;
}

int hal_fs_write(int fd, const void *buf, int len)
{
    lock();
    int rc;
    if (is_fat_fd(fd)) {
        vol_kind_t k = fd_kind(fd, false);
        ON_FAT(k, rc, fat_vol_write(fd - FAT_FD_BASE, buf, len));
        if (rc == HAL_FS_ENOVOL) {
            rc = fat_vol_write(fd - FAT_FD_BASE, buf, len);
        }
    } else {
        rc = fs_write(fd, buf, len);
    }
    unlock();
    return rc;
}

int hal_fs_close(int fd)
{
    lock();
    int rc;
    if (is_fat_fd(fd)) {
        bool sd = fd_kind(fd, false) == V_SD;
        if (sd) {
            sd_vol_begin(); /* notices a pulled card, so close only frees the handle */
        }
        rc = fat_vol_close(fd - FAT_FD_BASE);
        if (sd) {
            sd_vol_end();
        }
    } else {
        rc = fs_close(fd);
    }
    unlock();
    return rc;
}

int hal_fs_remove(const char *path)
{
    lock();
    int rc;
    const char *rel;
    vol_kind_t k = route(path, &rel);
    if (k == V_SD || k == V_DATA) {
        ON_FAT(k, rc, fat_vol_remove(fat_of(k), rel));
    } else {
        rc = fs_remove(path);
    }
    unlock();
    return rc;
}

int hal_fs_rename(const char *from, const char *to)
{
    lock();
    int rc;
    const char *a, *b;
    vol_kind_t ka = route(from, &a), kb = route(to, &b);
    if (ka != kb) {
        rc = HAL_FS_EINVAL; /* across volumes: copy instead */
    } else if (ka == V_SD || ka == V_DATA) {
        ON_FAT(ka, rc, fat_vol_rename(fat_of(ka), a, b));
    } else {
        rc = fs_rename(from, to);
    }
    unlock();
    return rc;
}

int hal_fs_mkdir(const char *path)
{
    lock();
    int rc;
    const char *rel;
    vol_kind_t k = route(path, &rel);
    if (k == V_SD || k == V_DATA) {
        ON_FAT(k, rc, fat_vol_mkdir(fat_of(k), rel));
    } else {
        rc = fs_mkdir(path);
    }
    unlock();
    return rc;
}

int hal_fs_stat(const char *path, hal_fs_entry_t *out)
{
    lock();
    int rc;
    const char *rel;
    vol_kind_t k = route(path, &rel);
    if (k == V_SD || k == V_DATA) {
        ON_FAT(k, rc, fat_vol_stat(fat_of(k), rel, out));
    } else {
        rc = fs_stat(path, out);
    }
    unlock();
    return rc;
}

int hal_fs_dir_open(const char *path)
{
    lock();
    int rc;
    const char *rel;
    vol_kind_t k = route(path, &rel);
    if (k == V_SD || k == V_DATA) {
        ON_FAT(k, rc, fat_handle(fat_vol_dir_open(fat_of(k), rel)));
    } else {
        rc = fs_dir_open(path);
    }
    unlock();
    return rc;
}

int hal_fs_dir_read(int dh, hal_fs_entry_t *out)
{
    lock();
    int rc;
    if (is_fat_fd(dh)) {
        vol_kind_t k = fd_kind(dh, true);
        ON_FAT(k, rc, fat_vol_dir_read(dh - FAT_FD_BASE, out));
        if (rc == HAL_FS_ENOVOL) {
            rc = fat_vol_dir_read(dh - FAT_FD_BASE, out);
        }
    } else {
        rc = fs_dir_read(dh, out);
    }
    unlock();
    return rc;
}

void hal_fs_dir_close(int dh)
{
    lock();
    if (is_fat_fd(dh)) {
        bool sd = fd_kind(dh, true) == V_SD;
        if (sd) {
            sd_vol_begin();
        }
        fat_vol_dir_close(dh - FAT_FD_BASE);
        if (sd) {
            sd_vol_end();
        }
    } else {
        fs_dir_close(dh);
    }
    unlock();
}

void hal_fs_init(void)
{
    lock();
    fs_init();
    if (!s_overlap) {
        data_mount();
    }
    sd_vol_init();
    unlock();
}
