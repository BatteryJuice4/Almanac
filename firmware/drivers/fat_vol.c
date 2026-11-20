#include "fat_vol.h"

#include <stdio.h>
#include <string.h>

#include "ff.h" /* before diskio.h, which uses its types */
#include "diskio.h"
#include "os/dt.h"
#include "os/tz.h"

#define TAG "sd"

static const fat_blk_t *s_blk; /* the device while mounted */
static FATFS s_fs;
static bool s_mounted;
static uint8_t s_gen; /* bumped at every mount/eject: stale handles fail */

typedef struct {
    bool used;
    uint8_t gen;
    FIL f;
} file_slot_t;

typedef struct {
    bool used;
    uint8_t gen;
    DIR d;
} dir_slot_t;

static file_slot_t s_files[FAT_VOL_FILES];
static dir_slot_t s_dirs[FAT_VOL_DIRS];
static FILINFO s_info; /* large with long names: static, not on the stack */

/* ---- FatFs disk interface (diskio.h) --------------------------------------------------- */

DSTATUS disk_initialize(BYTE pdrv)
{
    return (pdrv == 0 && s_blk) ? 0 : STA_NOINIT;
}

DSTATUS disk_status(BYTE pdrv)
{
    return (pdrv == 0 && s_blk) ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv != 0 || !s_blk) {
        return RES_NOTRDY;
    }
    return s_blk->read(s_blk->ctx, (uint32_t)sector, buff, count) ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    if (pdrv != 0 || !s_blk) {
        return RES_NOTRDY;
    }
    return s_blk->write(s_blk->ctx, (uint32_t)sector, buff, count) ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    if (pdrv != 0 || !s_blk) {
        return RES_NOTRDY;
    }
    switch (cmd) {
    case CTRL_SYNC:
        return s_blk->sync(s_blk->ctx) ? RES_OK : RES_ERROR;
    case GET_SECTOR_COUNT:
        *(LBA_t *)buff = s_blk->sectors;
        return RES_OK;
    case GET_BLOCK_SIZE:
        *(DWORD *)buff = 128; /* erase block unknown: align to 64 KB */
        return RES_OK;
    default:
        return RES_PARERR;
    }
}

DWORD get_fattime(void)
{
    dt_t t;
    dt_from_secs(tz_local(hal_rtc_get()), &t);
    if (t.year < 1980 || t.year > 2107) {
        t = (dt_t){.year = 2026, .month = 1, .day = 1};
    }
    return ((DWORD)(t.year - 1980) << 25) | ((DWORD)t.month << 21) | ((DWORD)t.day << 16) |
           ((DWORD)t.hour << 11) | ((DWORD)t.min << 5) | ((DWORD)t.sec >> 1);
}

/* ---- Helpers --------------------------------------------------------------------------- */

static int map_err(FRESULT r)
{
    switch (r) {
    case FR_OK:
        return 0;
    case FR_NO_FILE:
    case FR_NO_PATH:
        return HAL_FS_ENOENT;
    case FR_EXIST:
        return HAL_FS_EEXIST;
    case FR_DENIED:
        return HAL_FS_ENOSPC; /* full volume or directory; remove maps it itself */
    case FR_INVALID_NAME:
    case FR_INVALID_OBJECT:
    case FR_INVALID_PARAMETER:
        return HAL_FS_EINVAL;
    case FR_NO_FILESYSTEM:
    case FR_INVALID_DRIVE:
    case FR_NOT_ENABLED:
        return HAL_FS_ENOVOL;
    case FR_TOO_MANY_OPEN_FILES:
        return HAL_FS_EMFILE;
    default:
        return HAL_FS_EIO;
    }
}

static const char *fpath(const char *p)
{
    return (p && p[0]) ? p : "/";
}

static bool is_root(const char *p)
{
    return !p || !p[0] || (p[0] == '/' && !p[1]);
}

static file_slot_t *file(int fd)
{
    return (fd >= 0 && fd < FAT_VOL_FILES && s_files[fd].used) ? &s_files[fd] : NULL;
}

static void fill_entry(hal_fs_entry_t *out)
{
    snprintf(out->name, sizeof(out->name), "%.63s", s_info.fname);
    out->is_dir = (s_info.fattrib & AM_DIR) != 0;
    out->size = s_info.fsize > UINT32_MAX ? UINT32_MAX : (uint32_t)s_info.fsize;
}

/* ---- Mounting -------------------------------------------------------------------------- */

static void forget_handles(void)
{
    s_gen++;
    for (int i = 0; i < FAT_VOL_FILES; i++) {
        s_files[i].gen = (uint8_t)(s_gen - 1); /* keep `used`: the owner must close */
    }
    for (int i = 0; i < FAT_VOL_DIRS; i++) {
        s_dirs[i].gen = (uint8_t)(s_gen - 1);
    }
}

int fat_vol_mount(const fat_blk_t *blk)
{
    if (s_mounted) {
        fat_vol_unmount();
    }
    s_blk = blk;
    FRESULT r = f_mount(&s_fs, "", 1);
    if (r != FR_OK) {
        if (r == FR_NO_FILESYSTEM) {
            LOG_W(TAG, "card has no FAT/exFAT file system");
        } else {
            LOG_W(TAG, "mount failed (%d)", (int)r);
        }
        f_unmount("");
        s_blk = NULL;
        return map_err(r);
    }
    s_mounted = true;
    s_gen++;
    static const char *const types[] = {"?", "FAT12", "FAT16", "FAT32", "exFAT"};
    LOG_I(TAG, "mounted %s, %lu MB", types[s_fs.fs_type <= 4 ? s_fs.fs_type : 0],
          (unsigned long)(blk->sectors / 2048));
    return 0;
}

void fat_vol_unmount(void)
{
    if (!s_mounted) {
        return;
    }
    for (int i = 0; i < FAT_VOL_FILES; i++) {
        if (s_files[i].used && s_files[i].gen == s_gen) {
            f_close(&s_files[i].f);
        }
    }
    for (int i = 0; i < FAT_VOL_DIRS; i++) {
        if (s_dirs[i].used && s_dirs[i].gen == s_gen) {
            f_closedir(&s_dirs[i].d);
        }
    }
    forget_handles();
    f_unmount("");
    s_mounted = false;
    s_blk = NULL;
}

void fat_vol_eject(void)
{
    forget_handles();
    if (s_mounted) {
        s_blk = NULL; /* no I/O from here on */
        f_unmount("");
        s_mounted = false;
        LOG_I(TAG, "card removed");
    }
}

bool fat_vol_mounted(void)
{
    return s_mounted;
}

int fat_vol_open_count(void)
{
    int n = 0;
    for (int i = 0; i < FAT_VOL_FILES; i++) {
        n += s_files[i].used;
    }
    for (int i = 0; i < FAT_VOL_DIRS; i++) {
        n += s_dirs[i].used;
    }
    return n;
}

int64_t fat_vol_free_kb(void)
{
    if (!s_mounted) {
        return HAL_FS_ENOVOL;
    }
    DWORD clusters;
    FATFS *fs;
    FRESULT r = f_getfree("", &clusters, &fs);
    if (r != FR_OK) {
        return map_err(r);
    }
    return (int64_t)clusters * fs->csize / 2;
}

#ifdef PDA_FAT_MKFS
int fat_vol_format(const fat_blk_t *blk, bool exfat)
{
    if (s_mounted) {
        fat_vol_unmount();
    }
    static BYTE work[FF_MAX_SS];
    s_blk = blk;
    MKFS_PARM opt = {.fmt = exfat ? FM_EXFAT : (FM_FAT | FM_FAT32), .n_fat = 1};
    FRESULT r = f_mkfs("", &opt, work, sizeof(work));
    s_blk = NULL;
    return map_err(r);
}
#endif

/* ---- Files ----------------------------------------------------------------------------- */

int fat_vol_open(const char *path, unsigned mode)
{
    if (!s_mounted) {
        return HAL_FS_ENOVOL;
    }
    int fd = 0;
    while (fd < FAT_VOL_FILES && s_files[fd].used) {
        fd++;
    }
    if (fd == FAT_VOL_FILES) {
        return HAL_FS_EMFILE;
    }
    BYTE m = (mode & HAL_FS_WRITE) ? (FA_WRITE | FA_CREATE_ALWAYS) : FA_READ;
    FRESULT r = f_open(&s_files[fd].f, fpath(path), m);
    if (r != FR_OK) {
        return map_err(r);
    }
    s_files[fd].used = true;
    s_files[fd].gen = s_gen;
    return fd;
}

int fat_vol_read(int fd, void *buf, int len)
{
    file_slot_t *s = file(fd);
    if (!s || len < 0) {
        return HAL_FS_EINVAL;
    }
    if (s->gen != s_gen || !s_mounted) {
        return HAL_FS_ENOVOL;
    }
    UINT got;
    FRESULT r = f_read(&s->f, buf, (UINT)len, &got);
    return r == FR_OK ? (int)got : map_err(r);
}

int fat_vol_write(int fd, const void *buf, int len)
{
    file_slot_t *s = file(fd);
    if (!s || len < 0) {
        return HAL_FS_EINVAL;
    }
    if (s->gen != s_gen || !s_mounted) {
        return HAL_FS_ENOVOL;
    }
    UINT put;
    FRESULT r = f_write(&s->f, buf, (UINT)len, &put);
    if (r != FR_OK) {
        return map_err(r);
    }
    return put < (UINT)len ? HAL_FS_ENOSPC : (int)put;
}

int fat_vol_close(int fd)
{
    file_slot_t *s = file(fd);
    if (!s) {
        return HAL_FS_EINVAL;
    }
    s->used = false;
    if (s->gen != s_gen || !s_mounted) {
        return HAL_FS_ENOVOL;
    }
    return map_err(f_close(&s->f));
}

int fat_vol_remove(const char *path)
{
    if (!s_mounted) {
        return HAL_FS_ENOVOL;
    }
    if (is_root(path)) {
        return HAL_FS_EINVAL;
    }
    FRESULT r = f_unlink(path);
    return r == FR_DENIED ? HAL_FS_EEXIST : map_err(r); /* a directory that is not empty */
}

int fat_vol_rename(const char *from, const char *to)
{
    if (!s_mounted) {
        return HAL_FS_ENOVOL;
    }
    if (is_root(from) || is_root(to)) {
        return HAL_FS_EINVAL;
    }
    FRESULT r = f_stat(from, &s_info);
    if (r != FR_OK) {
        return map_err(r);
    }
    bool from_dir = (s_info.fattrib & AM_DIR) != 0;
    r = f_stat(to, &s_info);
    if (r == FR_OK) {
        if ((s_info.fattrib & AM_DIR) || from_dir) {
            return HAL_FS_EEXIST; /* only a file replaces a file */
        }
        if (strcmp(from, to) == 0) {
            return 0;
        }
        r = f_unlink(to); /* not atomic on FAT: see fat_vol.h */
        if (r != FR_OK) {
            return map_err(r);
        }
    } else if (r != FR_NO_FILE) {
        return map_err(r);
    }
    return map_err(f_rename(from, to));
}

int fat_vol_mkdir(const char *path)
{
    if (!s_mounted) {
        return HAL_FS_ENOVOL;
    }
    if (is_root(path)) {
        return HAL_FS_EEXIST;
    }
    return map_err(f_mkdir(path));
}

int fat_vol_stat(const char *path, hal_fs_entry_t *out)
{
    if (!s_mounted) {
        return HAL_FS_ENOVOL;
    }
    if (is_root(path)) {
        out->name[0] = '\0';
        out->is_dir = true;
        out->size = 0;
        return 0;
    }
    FRESULT r = f_stat(path, &s_info);
    if (r != FR_OK) {
        return map_err(r);
    }
    fill_entry(out);
    return 0;
}

/* ---- Directories ----------------------------------------------------------------------- */

int fat_vol_dir_open(const char *path)
{
    if (!s_mounted) {
        return HAL_FS_ENOVOL;
    }
    int dh = 0;
    while (dh < FAT_VOL_DIRS && s_dirs[dh].used) {
        dh++;
    }
    if (dh == FAT_VOL_DIRS) {
        return HAL_FS_EMFILE;
    }
    FRESULT r = f_opendir(&s_dirs[dh].d, fpath(path));
    if (r != FR_OK) {
        return map_err(r);
    }
    s_dirs[dh].used = true;
    s_dirs[dh].gen = s_gen;
    return dh;
}

int fat_vol_dir_read(int dh, hal_fs_entry_t *out)
{
    if (dh < 0 || dh >= FAT_VOL_DIRS || !s_dirs[dh].used) {
        return HAL_FS_EINVAL;
    }
    if (s_dirs[dh].gen != s_gen || !s_mounted) {
        return HAL_FS_ENOVOL;
    }
    for (;;) {
        FRESULT r = f_readdir(&s_dirs[dh].d, &s_info);
        if (r != FR_OK) {
            return map_err(r);
        }
        if (!s_info.fname[0]) {
            return 0;
        }
        if (strlen(s_info.fname) >= HAL_FS_NAME_MAX) {
            continue; /* too long for the HAL: it could not be opened anyway */
        }
        fill_entry(out);
        return 1;
    }
}

void fat_vol_dir_close(int dh)
{
    if (dh < 0 || dh >= FAT_VOL_DIRS || !s_dirs[dh].used) {
        return;
    }
    s_dirs[dh].used = false;
    if (s_dirs[dh].gen == s_gen && s_mounted) {
        f_closedir(&s_dirs[dh].d);
    }
}
