#include "fat_vol.h"

#include <stdio.h>
#include <string.h>

#include "ff.h" /* before diskio.h, which uses its types */
#include "diskio.h"
#include "os/dt.h"
#include "os/tz.h"

#define TAG "fat"

static const char *const s_names[FAT_VOL_COUNT] = {"sd"};

typedef struct {
    const fat_blk_t *blk; /* the device while mounted */
    FATFS fs;
    bool mounted;
    uint8_t gen; /* bumped at every mount/eject: stale handles fail */
} vol_t;

static vol_t s_vols[FAT_VOL_COUNT];

typedef struct {
    bool used;
    uint8_t vol;
    uint8_t gen;
    FIL f;
} file_slot_t;

typedef struct {
    bool used;
    uint8_t vol;
    uint8_t gen;
    DIR d;
    char path[HAL_FS_PATH_MAX + 8]; /* FatFs path, for the '#' check in dir_read */
} dir_slot_t;

static file_slot_t s_files[FAT_VOL_FILES];
static dir_slot_t s_dirs[FAT_VOL_DIRS];
static FILINFO s_info; /* large with long names: static, not on the stack */

/* FatFs paths with the drive number ("1:/memo/a.md"); two for rename. */
static char s_path[2][HAL_FS_PATH_MAX + 8];

/* ---- FatFs disk interface (diskio.h) --------------------------------------------------- */

static const fat_blk_t *dev(BYTE pdrv)
{
    return pdrv < FAT_VOL_COUNT ? s_vols[pdrv].blk : NULL;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    return dev(pdrv) ? 0 : STA_NOINIT;
}

DSTATUS disk_status(BYTE pdrv)
{
    return dev(pdrv) ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    const fat_blk_t *b = dev(pdrv);
    if (!b) {
        return RES_NOTRDY;
    }
    return b->read(b->ctx, (uint32_t)sector, buff, count) ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    const fat_blk_t *b = dev(pdrv);
    if (!b) {
        return RES_NOTRDY;
    }
    return b->write(b->ctx, (uint32_t)sector, buff, count) ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    const fat_blk_t *b = dev(pdrv);
    if (!b) {
        return RES_NOTRDY;
    }
    switch (cmd) {
    case CTRL_SYNC:
        return b->sync(b->ctx) ? RES_OK : RES_ERROR;
    case GET_SECTOR_COUNT:
        *(LBA_t *)buff = b->sectors;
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

static bool vol_ok(int vol)
{
    return vol >= 0 && vol < FAT_VOL_COUNT;
}

static bool is_root(const char *p)
{
    return !p || !p[0] || (p[0] == '/' && !p[1]);
}

/* The FatFs path for `p` on `vol` in buffer `which`, or NULL if too long. */
static const char *fpath(int vol, const char *p, int which)
{
    const char *rel = (p && p[0]) ? p : "/";
    int n = snprintf(s_path[which], sizeof(s_path[which]), "%d:%s", vol, rel);
    return n > 0 && n < (int)sizeof(s_path[which]) ? s_path[which] : NULL;
}

static const char *drive(int vol)
{
    static const char *const drives[FAT_VOL_COUNT] = {"0:"};
    return drives[vol];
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
    /* FAT keeps local wall time (get_fattime): report seconds since 1970 UTC, as the other
     * volumes do, so times compare with the clock (Mail's clean-up) and show as dates. */
    dt_t t = {.year = (int16_t)(1980 + (s_info.fdate >> 9)),
              .month = (int8_t)((s_info.fdate >> 5) & 15),
              .day = (int8_t)(s_info.fdate & 31),
              .hour = (int8_t)(s_info.ftime >> 11),
              .min = (int8_t)((s_info.ftime >> 5) & 63),
              .sec = (int8_t)((s_info.ftime & 31) * 2)};
    int64_t utc = t.month >= 1 && t.day >= 1 ? tz_utc(dt_to_secs(&t)) : 0;
    out->mtime = utc > 0 && utc <= (int64_t)UINT32_MAX ? (uint32_t)utc : 0;
}

/*
 * Finishes an interrupted replace of `path` (see fat_vol.h): if "<path>#" exists it is
 * the complete new file, so it takes the place of <path>.
 */
static void recover(int vol, const char *path)
{
    if (is_root(path) || strlen(path) + 2 > HAL_FS_PATH_MAX) {
        return;
    }
    char mark[HAL_FS_PATH_MAX + 8];
    snprintf(mark, sizeof(mark), "%d:%s#", vol, path);
    if (f_stat(mark, &s_info) != FR_OK || (s_info.fattrib & AM_DIR)) {
        return;
    }
    const char *p = fpath(vol, path, 1);
    if (!p) {
        return;
    }
    FRESULT r = f_unlink(p);
    if (r == FR_OK || r == FR_NO_FILE) {
        r = f_rename(mark, p);
    }
    LOG_W(TAG, "%s: finished replacing %s (%d)", s_names[vol], path, (int)r);
}

/* ---- Mounting -------------------------------------------------------------------------- */

static void forget_handles(int vol)
{
    vol_t *v = &s_vols[vol];
    v->gen++;
    for (int i = 0; i < FAT_VOL_FILES; i++) {
        if (s_files[i].vol == vol) {
            s_files[i].gen = (uint8_t)(v->gen - 1); /* keep `used`: the owner must close */
        }
    }
    for (int i = 0; i < FAT_VOL_DIRS; i++) {
        if (s_dirs[i].vol == vol) {
            s_dirs[i].gen = (uint8_t)(v->gen - 1);
        }
    }
}

int fat_vol_mount(int vol, const fat_blk_t *blk)
{
    if (!vol_ok(vol)) {
        return HAL_FS_EINVAL;
    }
    vol_t *v = &s_vols[vol];
    if (v->mounted) {
        fat_vol_unmount(vol);
    }
    v->blk = blk;
    FRESULT r = f_mount(&v->fs, drive(vol), 1);
    if (r != FR_OK) {
        if (r == FR_NO_FILESYSTEM) {
            LOG_W(TAG, "%s: no FAT/exFAT file system", s_names[vol]);
        } else {
            LOG_W(TAG, "%s: mount failed (%d)", s_names[vol], (int)r);
        }
        f_unmount(drive(vol));
        v->blk = NULL;
        return map_err(r);
    }
    v->mounted = true;
    v->gen++;
    static const char *const types[] = {"?", "FAT12", "FAT16", "FAT32", "exFAT"};
    LOG_I(TAG, "%s: mounted %s, %lu KB", s_names[vol],
          types[v->fs.fs_type <= 4 ? v->fs.fs_type : 0], (unsigned long)(blk->sectors / 2));
    return 0;
}

void fat_vol_unmount(int vol)
{
    if (!vol_ok(vol) || !s_vols[vol].mounted) {
        return;
    }
    vol_t *v = &s_vols[vol];
    for (int i = 0; i < FAT_VOL_FILES; i++) {
        if (s_files[i].used && s_files[i].vol == vol && s_files[i].gen == v->gen) {
            f_close(&s_files[i].f);
        }
    }
    for (int i = 0; i < FAT_VOL_DIRS; i++) {
        if (s_dirs[i].used && s_dirs[i].vol == vol && s_dirs[i].gen == v->gen) {
            f_closedir(&s_dirs[i].d);
        }
    }
    forget_handles(vol);
    f_unmount(drive(vol));
    if (v->blk) {
        v->blk->sync(v->blk->ctx);
    }
    v->mounted = false;
    v->blk = NULL;
}

void fat_vol_eject(int vol)
{
    if (!vol_ok(vol)) {
        return;
    }
    vol_t *v = &s_vols[vol];
    forget_handles(vol);
    if (v->mounted) {
        v->blk = NULL; /* no I/O from here on */
        f_unmount(drive(vol));
        v->mounted = false;
        LOG_I(TAG, "%s: removed", s_names[vol]);
    }
}

bool fat_vol_mounted(int vol)
{
    return vol_ok(vol) && s_vols[vol].mounted;
}

int fat_vol_open_count(int vol)
{
    int n = 0;
    for (int i = 0; i < FAT_VOL_FILES; i++) {
        n += s_files[i].used && s_files[i].vol == vol;
    }
    for (int i = 0; i < FAT_VOL_DIRS; i++) {
        n += s_dirs[i].used && s_dirs[i].vol == vol;
    }
    return n;
}

int fat_vol_handle_vol(int h, bool dir)
{
    if (dir) {
        return (h >= 0 && h < FAT_VOL_DIRS && s_dirs[h].used) ? s_dirs[h].vol : -1;
    }
    return file(h) ? s_files[h].vol : -1;
}

int64_t fat_vol_free_kb(int vol)
{
    if (!fat_vol_mounted(vol)) {
        return HAL_FS_ENOVOL;
    }
    DWORD clusters;
    FATFS *fs;
    FRESULT r = f_getfree(drive(vol), &clusters, &fs);
    if (r != FR_OK) {
        return map_err(r);
    }
    return (int64_t)clusters * fs->csize / 2;
}

#ifdef PDA_FAT_MKFS
int fat_vol_format(int vol, const fat_blk_t *blk, bool exfat, uint32_t cluster, const char *label)
{
    if (!vol_ok(vol)) {
        return HAL_FS_EINVAL;
    }
    if (s_vols[vol].mounted) {
        fat_vol_unmount(vol);
    }
    static BYTE work[FF_MAX_SS];
    s_vols[vol].blk = blk;
    MKFS_PARM opt = {.fmt = exfat ? FM_EXFAT : (FM_FAT | FM_FAT32), .n_fat = 1, .au_size = cluster};
    FRESULT r = f_mkfs(drive(vol), &opt, work, sizeof(work));
#if FF_USE_LABEL
    if (r == FR_OK && label) {
        r = f_mount(&s_vols[vol].fs, drive(vol), 1);
        if (r == FR_OK) {
            char l[16];
            snprintf(l, sizeof(l), "%s%.11s", drive(vol), label);
            r = f_setlabel(l);
            f_unmount(drive(vol));
        }
    }
#else
    (void)label;
#endif
    blk->sync(blk->ctx);
    s_vols[vol].blk = NULL;
    return map_err(r);
}
#endif

/* ---- Files ----------------------------------------------------------------------------- */

int fat_vol_open(int vol, const char *path, unsigned mode)
{
    if (!fat_vol_mounted(vol)) {
        return vol_ok(vol) ? HAL_FS_ENOVOL : HAL_FS_EINVAL;
    }
    int fd = 0;
    while (fd < FAT_VOL_FILES && s_files[fd].used) {
        fd++;
    }
    if (fd == FAT_VOL_FILES) {
        return HAL_FS_EMFILE;
    }
    if (!(mode & HAL_FS_WRITE)) {
        recover(vol, path);
    }
    const char *p = fpath(vol, path, 0);
    if (!p) {
        return HAL_FS_EINVAL;
    }
    BYTE m = !(mode & HAL_FS_WRITE)   ? FA_READ
             : (mode & HAL_FS_UPDATE) ? (FA_READ | FA_WRITE | FA_OPEN_EXISTING)
             : (mode & HAL_FS_APPEND) ? (FA_WRITE | FA_OPEN_APPEND)
                                      : (FA_WRITE | FA_CREATE_ALWAYS);
    FRESULT r = f_open(&s_files[fd].f, p, m);
    if (r != FR_OK) {
        return map_err(r);
    }
    s_files[fd].used = true;
    s_files[fd].vol = (uint8_t)vol;
    s_files[fd].gen = s_vols[vol].gen;
    return fd;
}

static bool live(const file_slot_t *s)
{
    const vol_t *v = &s_vols[s->vol];
    return s->gen == v->gen && v->mounted;
}

int fat_vol_read(int fd, void *buf, int len)
{
    file_slot_t *s = file(fd);
    if (!s || len < 0) {
        return HAL_FS_EINVAL;
    }
    if (!live(s)) {
        return HAL_FS_ENOVOL;
    }
    UINT got;
    FRESULT r = f_read(&s->f, buf, (UINT)len, &got);
    return r == FR_OK ? (int)got : map_err(r);
}

int32_t fat_vol_seek(int fd, uint32_t offset)
{
    file_slot_t *s = file(fd);
    if (!s) {
        return HAL_FS_EINVAL;
    }
    if (!live(s)) {
        return HAL_FS_ENOVOL;
    }
    FSIZE_t size = f_size(&s->f);
    FRESULT r = f_lseek(&s->f, offset < size ? offset : size); /* never grows the file */
    return r == FR_OK ? (int32_t)f_tell(&s->f) : map_err(r);
}

int fat_vol_write(int fd, const void *buf, int len)
{
    file_slot_t *s = file(fd);
    if (!s || len < 0) {
        return HAL_FS_EINVAL;
    }
    if (!live(s)) {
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
    if (!live(s)) {
        return HAL_FS_ENOVOL;
    }
    return map_err(f_close(&s->f));
}

int fat_vol_truncate(int vol, const char *path, uint32_t size)
{
    if (!fat_vol_mounted(vol)) {
        return vol_ok(vol) ? HAL_FS_ENOVOL : HAL_FS_EINVAL;
    }
    recover(vol, path);
    const char *p = fpath(vol, path, 0);
    if (!p) {
        return HAL_FS_EINVAL;
    }
    static FIL f; /* one at a time (the HAL's lock): too big for a task's stack */
    FRESULT r = f_open(&f, p, FA_WRITE | FA_OPEN_EXISTING);
    if (r != FR_OK) {
        return map_err(r);
    }
    if (size < f_size(&f)) {
        r = f_lseek(&f, size);
        if (r == FR_OK) {
            r = f_truncate(&f);
        }
    }
    FRESULT rc = f_close(&f);
    return map_err(r != FR_OK ? r : rc);
}

int fat_vol_space(int vol, uint32_t *total_kb, uint32_t *free_kb)
{
    if (!fat_vol_mounted(vol)) {
        return vol_ok(vol) ? HAL_FS_ENOVOL : HAL_FS_EINVAL;
    }
    const char *p = fpath(vol, "/", 0);
    FATFS *fs;
    DWORD clusters;
    FRESULT r = p ? f_getfree(p, &clusters, &fs) : FR_INVALID_NAME;
    if (r != FR_OK) {
        return map_err(r);
    }
    *total_kb = (uint32_t)((uint64_t)(fs->n_fatent - 2) * fs->csize / 2); /* 512-byte sectors */
    *free_kb = (uint32_t)((uint64_t)clusters * fs->csize / 2);
    return 0;
}

int fat_vol_remove(int vol, const char *path)
{
    if (!fat_vol_mounted(vol)) {
        return vol_ok(vol) ? HAL_FS_ENOVOL : HAL_FS_EINVAL;
    }
    if (is_root(path)) {
        return HAL_FS_EINVAL;
    }
    recover(vol, path); /* else "<path>#" would bring the file back */
    const char *p = fpath(vol, path, 0);
    if (!p) {
        return HAL_FS_EINVAL;
    }
    FRESULT r = f_unlink(p);
    return r == FR_DENIED ? HAL_FS_EEXIST : map_err(r); /* a directory that is not empty */
}

int fat_vol_rename(int vol, const char *from, const char *to)
{
    if (!fat_vol_mounted(vol)) {
        return vol_ok(vol) ? HAL_FS_ENOVOL : HAL_FS_EINVAL;
    }
    if (is_root(from) || is_root(to)) {
        return HAL_FS_EINVAL;
    }
    const char *a = fpath(vol, from, 0), *b = fpath(vol, to, 1);
    if (!a || !b) {
        return HAL_FS_EINVAL;
    }
    FRESULT r = f_stat(a, &s_info);
    if (r != FR_OK) {
        return map_err(r);
    }
    bool from_dir = (s_info.fattrib & AM_DIR) != 0;
    r = f_stat(b, &s_info);
    if (r == FR_NO_FILE) {
        return map_err(f_rename(a, b));
    }
    if (r != FR_OK) {
        return map_err(r);
    }
    if ((s_info.fattrib & AM_DIR) || from_dir) {
        return HAL_FS_EEXIST; /* only a file replaces a file */
    }
    if (strcmp(from, to) == 0) {
        return 0;
    }
    /* Replace: from -> to#, remove to, to# -> to (see fat_vol.h). */
    char mark[HAL_FS_PATH_MAX + 8];
    if (snprintf(mark, sizeof(mark), "%s#", b) >= (int)sizeof(mark)) {
        return HAL_FS_EINVAL;
    }
    r = f_unlink(mark); /* a stale one from an older replace */
    if (r != FR_OK && r != FR_NO_FILE) {
        return map_err(r);
    }
    r = f_rename(a, mark);
    if (r == FR_OK) {
        r = f_unlink(b);
    }
    if (r == FR_OK) {
        r = f_rename(mark, b);
    }
    return map_err(r);
}

int fat_vol_mkdir(int vol, const char *path)
{
    if (!fat_vol_mounted(vol)) {
        return vol_ok(vol) ? HAL_FS_ENOVOL : HAL_FS_EINVAL;
    }
    if (is_root(path)) {
        return HAL_FS_EEXIST;
    }
    const char *p = fpath(vol, path, 0);
    return p ? map_err(f_mkdir(p)) : HAL_FS_EINVAL;
}

int fat_vol_stat(int vol, const char *path, hal_fs_entry_t *out)
{
    if (!fat_vol_mounted(vol)) {
        return vol_ok(vol) ? HAL_FS_ENOVOL : HAL_FS_EINVAL;
    }
    if (is_root(path)) {
        out->name[0] = '\0';
        out->is_dir = true;
        out->size = 0;
        out->mtime = 0;
        return 0;
    }
    recover(vol, path);
    const char *p = fpath(vol, path, 0);
    if (!p) {
        return HAL_FS_EINVAL;
    }
    FRESULT r = f_stat(p, &s_info);
    if (r != FR_OK) {
        return map_err(r);
    }
    fill_entry(out);
    return 0;
}

/* ---- Directories ----------------------------------------------------------------------- */

int fat_vol_dir_open(int vol, const char *path)
{
    if (!fat_vol_mounted(vol)) {
        return vol_ok(vol) ? HAL_FS_ENOVOL : HAL_FS_EINVAL;
    }
    int dh = 0;
    while (dh < FAT_VOL_DIRS && s_dirs[dh].used) {
        dh++;
    }
    if (dh == FAT_VOL_DIRS) {
        return HAL_FS_EMFILE;
    }
    const char *p = fpath(vol, path, 0);
    if (!p) {
        return HAL_FS_EINVAL;
    }
    FRESULT r = f_opendir(&s_dirs[dh].d, p);
    if (r != FR_OK) {
        return map_err(r);
    }
    snprintf(s_dirs[dh].path, sizeof(s_dirs[dh].path), "%s", strcmp(p + 2, "/") ? p : drive(vol));
    s_dirs[dh].used = true;
    s_dirs[dh].vol = (uint8_t)vol;
    s_dirs[dh].gen = s_vols[vol].gen;
    return dh;
}

int fat_vol_dir_read(int dh, hal_fs_entry_t *out)
{
    if (dh < 0 || dh >= FAT_VOL_DIRS || !s_dirs[dh].used) {
        return HAL_FS_EINVAL;
    }
    const vol_t *v = &s_vols[s_dirs[dh].vol];
    if (s_dirs[dh].gen != v->gen || !v->mounted) {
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
        size_t n = strlen(s_info.fname);
        if (n >= HAL_FS_NAME_MAX) {
            continue; /* too long for the HAL: it could not be opened anyway */
        }
        fill_entry(out);
        if (n > 1 && out->name[n - 1] == '#' && !out->is_dir) {
            /* Half of an interrupted replace. If the old file is gone, list it under
             * its real name (opening it finishes the replace); else skip it. */
            out->name[n - 1] = '\0';
            char p[sizeof(s_dirs[dh].path) + HAL_FS_NAME_MAX + 1];
            snprintf(p, sizeof(p), "%s/%s", s_dirs[dh].path, out->name);
            if (f_stat(p, &s_info) == FR_OK) {
                continue;
            }
        }
        return 1;
    }
}

void fat_vol_dir_close(int dh)
{
    if (dh < 0 || dh >= FAT_VOL_DIRS || !s_dirs[dh].used) {
        return;
    }
    s_dirs[dh].used = false;
    const vol_t *v = &s_vols[s_dirs[dh].vol];
    if (s_dirs[dh].gen == v->gen && v->mounted) {
        f_closedir(&s_dirs[dh].d);
    }
}
