/*
 * fs_posix.c — storage HAL on host folders, for the simulator and the unit tests.
 *
 * /flash/... and /sd/... map to <root>/flash/... and <root>/sd/... . The SD volume
 * counts as "mounted" when its folder exists (created at start: a card is in), so a test
 * can remove the folder to simulate a missing card. While USB sync shares the card with
 * a PC (fs_posix_share_card), /sd is unmounted, as on the device.
 *
 * With fs_posix_set_sd_image() (pda-sim --sd-image FILE), /sd is instead the firmware's
 * own FAT code (drivers/fat_vol.c) on a disk image: a copy of a real card (dd) or a new
 * 64 MB image formatted on first use. Its handles start at SD_FD_BASE, as on the device.
 */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32 /* Almanac Desktop's Windows build (MinGW): mkdir takes no mode */
#include <direct.h>
#include <io.h> /* _chsize_s */
#include <windows.h>
#define mkdir(path, mode) _mkdir(path)
#endif

#include "drivers/fat_vol.h"
#include "fs_posix.h"
#include "speed.h"
#include "hal.h"

#define MAX_FILES 8
#define MAX_DIRS  4

#define SD_FD_BASE      16
#define IMG_NEW_SECTORS (64u * 2048u) /* 64 MB */

static char s_root[512] = "sim-data";
static bool s_card_shared;
static char s_img_path[512];
static FILE *s_img;
static fat_blk_t s_img_blk;
static FILE *s_files[MAX_FILES];
static DIR *s_dirs[MAX_DIRS];
static char s_dir_path[MAX_DIRS][600]; /* each open folder's host path, for stat() */

static char s_sd_dir[512]; /* "" = <root>/sd */

void fs_posix_set_sd_dir(const char *dir)
{
    snprintf(s_sd_dir, sizeof(s_sd_dir), "%s", dir ? dir : "");
}

/* Host folder of a volume ("/sd" or "/flash"). */
static void vol_host(const char *volume, char *out, size_t cap)
{
    if (s_sd_dir[0] && strcmp(volume, "/sd") == 0) {
        snprintf(out, cap, "%s", s_sd_dir);
    } else {
        snprintf(out, cap, "%s%s", s_root, volume);
    }
}

void fs_posix_set_root(const char *root)
{
    snprintf(s_root, sizeof(s_root), "%s", root);
}

/* ---- SD card image ---------------------------------------------------------------------- */

void fs_posix_set_sd_image(const char *path)
{
    snprintf(s_img_path, sizeof(s_img_path), "%s", path ? path : "");
}

static bool img_read(void *ctx, uint32_t lba, uint8_t *buf, uint32_t n)
{
    return fseeko(s_img, (off_t)lba * 512, SEEK_SET) == 0 && fread(buf, 512, n, s_img) == n;
}

static bool img_write(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t n)
{
    return fseeko(s_img, (off_t)lba * 512, SEEK_SET) == 0 && fwrite(buf, 512, n, s_img) == n;
}

static bool img_sync(void *ctx)
{
    return fflush(s_img) == 0;
}

static void img_mount(void)
{
    s_img = fopen(s_img_path, "r+b");
    bool fresh = false;
    if (!s_img) {
        s_img = fopen(s_img_path, "w+b");
        if (!s_img || ftruncate(fileno(s_img), (off_t)IMG_NEW_SECTORS * 512) != 0) {
            LOG_E("fs", "cannot create SD image %s", s_img_path);
            return;
        }
        fresh = true;
    }
    fseeko(s_img, 0, SEEK_END);
    s_img_blk = (fat_blk_t){NULL, img_read, img_write, img_sync, (uint32_t)(ftello(s_img) / 512)};
    if (fresh) {
        LOG_I("fs", "new SD image %s: formatting %lu MB", s_img_path,
              (unsigned long)(s_img_blk.sectors / 2048));
        fat_vol_format(FAT_VOL_SD, &s_img_blk, false, 0, NULL);
    }
    fat_vol_mount(FAT_VOL_SD, &s_img_blk);
}

static const char *img_path(const char *path)
{
    if (s_img && !s_card_shared && path && strncmp(path, "/sd", 3) == 0 &&
        (path[3] == '/' || path[3] == '\0')) {
        return path + 3;
    }
    return NULL;
}

static int img_handle(int rc)
{
    return rc < 0 ? rc : rc + SD_FD_BASE;
}

/* ---- Folders ---------------------------------------------------------------------------- */

static int err_code(void)
{
    switch (errno) {
    case ENOENT:
    case ENOTDIR:
        return HAL_FS_ENOENT;
    case EEXIST:
    case ENOTEMPTY:
        return HAL_FS_EEXIST;
    case ENOSPC:
        return HAL_FS_ENOSPC;
    case EMFILE:
    case ENFILE:
        return HAL_FS_EMFILE;
    case EINVAL:
    case ENAMETOOLONG:
        return HAL_FS_EINVAL;
    default:
        return HAL_FS_EIO;
    }
}

static bool vol_prefix(const char *path, const char *vol)
{
    size_t n = strlen(vol);
    return strncmp(path, vol, n) == 0 && (path[n] == '/' || path[n] == '\0');
}

/* Host path for a device path; false if the path is not on a known volume. */
static int host_path(const char *path, char *out, size_t cap)
{
    if (!path || (!vol_prefix(path, "/flash") && !vol_prefix(path, "/sd"))) {
        return HAL_FS_EINVAL;
    }
    if (strstr(path, "/..") || strlen(path) >= HAL_FS_PATH_MAX) {
        return HAL_FS_EINVAL;
    }
    if (vol_prefix(path, "/sd") && !hal_fs_mounted("/sd")) {
        return HAL_FS_ENOVOL;
    }
    int n = vol_prefix(path, "/sd") && s_sd_dir[0] ? snprintf(out, cap, "%s%s", s_sd_dir, path + 3)
                                                   : snprintf(out, cap, "%s%s", s_root, path);
    if (n < 0 || (size_t)n >= cap) {
        return HAL_FS_EINVAL;
    }
    return 0;
}

void hal_fs_init(void)
{
    char p[600];
    mkdir(s_root, 0755);
    snprintf(p, sizeof(p), "%s/flash", s_root);
    mkdir(p, 0755);
    if (!s_sd_dir[0]) {
        snprintf(p, sizeof(p), "%s/sd", s_root);
        mkdir(p, 0755);
    }
    if (s_img_path[0] && !s_img) {
        img_mount();
    }
}

bool hal_fs_mounted(const char *volume)
{
    if (strcmp(volume, "/sd") == 0 && s_card_shared) {
        return false;
    }
    if (s_img && strcmp(volume, "/sd") == 0) {
        return fat_vol_mounted(FAT_VOL_SD);
    }
    char p[600];
    struct stat st;
    vol_host(volume, p, sizeof(p));
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

int fs_posix_host_path(const char *path, char *out, size_t cap)
{
    if (img_path(path)) {
        return HAL_FS_EINVAL; /* inside a FAT image: no host file */
    }
    int rc = host_path(path, out, cap);
    return rc < 0 ? rc : 0;
}

/* Which files are on the card, for the device-speed mode's storage times (speed.h). */
static bool s_on_sd[MAX_FILES];

static bool is_sd_path(const char *path)
{
    return strncmp(path, "/sd", 3) == 0 && (path[3] == '/' || path[3] == '\0');
}

int hal_fs_open(const char *path, unsigned mode)
{
    speed_fs(is_sd_path(path), false, -1);
    if (img_path(path)) {
        return img_handle(fat_vol_open(FAT_VOL_SD, img_path(path), mode));
    }
    char p[600];
    int rc = host_path(path, p, sizeof(p));
    if (rc < 0) {
        return rc;
    }
    int fd = 0;
    while (fd < MAX_FILES && s_files[fd]) {
        fd++;
    }
    if (fd == MAX_FILES) {
        return HAL_FS_EMFILE;
    }
    FILE *f = fopen(p, !(mode & HAL_FS_WRITE)    ? "rb"
                       : (mode & HAL_FS_UPDATE) ? "r+b"
                       : (mode & HAL_FS_APPEND) ? "ab"
                                                : "wb");
    if (!f) {
        return err_code();
    }
    s_files[fd] = f;
    s_on_sd[fd] = is_sd_path(path);
    return fd;
}

static FILE *file(int fd)
{
    return (fd >= 0 && fd < MAX_FILES) ? s_files[fd] : NULL;
}

int hal_fs_read(int fd, void *buf, int len)
{
    if (fd >= SD_FD_BASE) {
        int n = fat_vol_read(fd - SD_FD_BASE, buf, len);
        speed_fs(true, false, n > 0 ? n : 0);
        return n;
    }
    FILE *f = file(fd);
    if (!f || len < 0) {
        return HAL_FS_EINVAL;
    }
    speed_exclude_begin(); /* the PC's own file call is not the device's time */
    size_t n = fread(buf, 1, (size_t)len, f);
    speed_exclude_end();
    speed_fs(s_on_sd[fd], false, (int)n);
    return ferror(f) ? HAL_FS_EIO : (int)n;
}

int32_t hal_fs_seek(int fd, uint32_t offset)
{
    if (fd >= SD_FD_BASE) {
        return fat_vol_seek(fd - SD_FD_BASE, offset);
    }
    FILE *f = file(fd);
    if (!f || fseek(f, 0, SEEK_END) != 0) {
        return HAL_FS_EINVAL;
    }
    long size = ftell(f);
    long to = (long)offset < size ? (long)offset : size;
    return fseek(f, to, SEEK_SET) == 0 ? (int32_t)to : HAL_FS_EIO;
}

int hal_fs_write(int fd, const void *buf, int len)
{
    if (fd >= SD_FD_BASE) {
        int n = fat_vol_write(fd - SD_FD_BASE, buf, len);
        speed_fs(true, true, n > 0 ? n : 0);
        return n;
    }
    FILE *f = file(fd);
    if (!f || len < 0) {
        return HAL_FS_EINVAL;
    }
    speed_exclude_begin();
    size_t n = fwrite(buf, 1, (size_t)len, f);
    speed_exclude_end();
    speed_fs(s_on_sd[fd], true, (int)n);
    return n == (size_t)len ? (int)n : err_code();
}

int hal_fs_close(int fd)
{
    if (fd >= SD_FD_BASE) {
        return fat_vol_close(fd - SD_FD_BASE);
    }
    FILE *f = file(fd);
    if (!f) {
        return HAL_FS_EINVAL;
    }
    s_files[fd] = NULL;
    return fclose(f) == 0 ? 0 : err_code();
}

static bool is_volume_root(const char *path)
{
    return strcmp(path, "/flash") == 0 || strcmp(path, "/flash/") == 0 ||
           strcmp(path, "/sd") == 0 || strcmp(path, "/sd/") == 0;
}

int hal_fs_space(const char *volume, uint32_t *total_kb, uint32_t *free_kb)
{
    if (!hal_fs_mounted(volume)) {
        return HAL_FS_ENOVOL;
    }
    if (img_path(volume)) {
        return fat_vol_space(FAT_VOL_SD, total_kb, free_kb);
    }
    /* Not the PC's disk: a made-up card, the same on every run. */
    bool sd = strcmp(volume, "/sd") == 0;
    *total_kb = sd ? 31154688u : 8192u;
    *free_kb = sd ? 30408704u : 8000u;
    return 0;
}

int hal_fs_truncate(const char *path, uint32_t size)
{
    if (img_path(path)) {
        return fat_vol_truncate(FAT_VOL_SD, img_path(path), size);
    }
    char p[600];
    int rc = host_path(path, p, sizeof(p));
    if (rc < 0) {
        return rc;
    }
    struct stat st;
    if (stat(p, &st) != 0) {
        return err_code();
    }
    if ((uint32_t)st.st_size <= size) {
        return 0; /* never grows */
    }
#ifdef _WIN32
    FILE *f = fopen(p, "r+b");
    if (!f) {
        return err_code();
    }
    int bad = _chsize_s(_fileno(f), (__int64)size);
    fclose(f);
    return bad ? HAL_FS_EIO : 0;
#else
    return truncate(p, (off_t)size) == 0 ? 0 : err_code();
#endif
}

#ifdef _WIN32
/* Windows refuses to move or delete what another program has open, and a virus scanner or
 * the search index opens every new file for a moment: so try again for a second. True: one
 * more time. Anything else that went wrong is logged, as hal.h's codes say little. */
static bool win_again(const char *what, const char *path, int *tries)
{
    DWORD e = GetLastError();
    if ((e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) &&
        ++*tries <= 20) {
        Sleep(50);
        return true;
    }
    if (e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND) {
        LOG_W("fs", "can't %s %s (Windows error %lu)", what, path, (unsigned long)e);
    }
    SetLastError(e);
    return false;
}

static int win_code(void)
{
    DWORD e = GetLastError();
    return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? HAL_FS_ENOENT : HAL_FS_EIO;
}
#endif

int hal_fs_remove(const char *path)
{
    if (img_path(path)) {
        return fat_vol_remove(FAT_VOL_SD, img_path(path));
    }
    char p[600];
    if (path && is_volume_root(path)) {
        return HAL_FS_EINVAL;
    }
    int rc = host_path(path, p, sizeof(p));
    if (rc < 0) {
        return rc;
    }
#ifdef _WIN32
    /* hal.h: files and empty directories; Windows' remove() takes files only. */
    struct stat st;
    bool dir = stat(p, &st) == 0 && S_ISDIR(st.st_mode);
    int tries = 0;
    while (!(dir ? RemoveDirectoryA(p) : DeleteFileA(p))) {
        if (dir && GetLastError() == ERROR_DIR_NOT_EMPTY) {
            return HAL_FS_EEXIST; /* as err_code() says it */
        }
        if (!win_again("delete", p, &tries)) {
            return win_code();
        }
    }
    return 0;
#else
    return remove(p) == 0 ? 0 : err_code();
#endif
}

int hal_fs_rename(const char *from, const char *to)
{
    if (img_path(from) || img_path(to)) {
        return (img_path(from) && img_path(to))
                   ? fat_vol_rename(FAT_VOL_SD, img_path(from), img_path(to))
                   : HAL_FS_EINVAL;
    }
    char a[600], b[600];
    if (!from || !to || is_volume_root(from) || is_volume_root(to)) {
        return HAL_FS_EINVAL;
    }
    int rc = host_path(from, a, sizeof(a));
    if (rc < 0 || (rc = host_path(to, b, sizeof(b))) < 0) {
        return rc;
    }
#ifdef _WIN32
    /* hal.h: rename replaces the target; Windows' rename() refuses an existing one. */
    int tries = 0;
    while (!MoveFileExA(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        if (!win_again("move", a, &tries)) {
            return win_code();
        }
    }
    return 0;
#else
    return rename(a, b) == 0 ? 0 : err_code();
#endif
}

int hal_fs_mkdir(const char *path)
{
    if (img_path(path)) {
        return fat_vol_mkdir(FAT_VOL_SD, img_path(path));
    }
    char p[600];
    int rc = host_path(path, p, sizeof(p));
    if (rc < 0) {
        return rc;
    }
    return mkdir(p, 0755) == 0 ? 0 : err_code();
}

int hal_fs_stat(const char *path, hal_fs_entry_t *out)
{
    if (img_path(path)) {
        return fat_vol_stat(FAT_VOL_SD, img_path(path), out);
    }
    char p[600];
    int rc = host_path(path, p, sizeof(p));
    if (rc < 0) {
        return rc;
    }
    struct stat st;
    if (stat(p, &st) != 0) {
        return err_code();
    }
    const char *slash = strrchr(path, '/');
    snprintf(out->name, sizeof(out->name), "%s", slash ? slash + 1 : path);
    out->is_dir = S_ISDIR(st.st_mode);
    out->size = (uint32_t)st.st_size;
    out->mtime = (uint32_t)st.st_mtime;
    return 0;
}

int hal_fs_dir_open(const char *path)
{
    if (img_path(path)) {
        return img_handle(fat_vol_dir_open(FAT_VOL_SD, img_path(path)));
    }
    char p[600];
    int rc = host_path(path, p, sizeof(p));
    if (rc < 0) {
        return rc;
    }
    int dh = 0;
    while (dh < MAX_DIRS && s_dirs[dh]) {
        dh++;
    }
    if (dh == MAX_DIRS) {
        return HAL_FS_EMFILE;
    }
    DIR *d = opendir(p);
    if (!d) {
        return err_code();
    }
    s_dirs[dh] = d;
    snprintf(s_dir_path[dh], sizeof(s_dir_path[dh]), "%s", p);
    return dh;
}

int hal_fs_dir_read(int dh, hal_fs_entry_t *out)
{
    if (dh >= SD_FD_BASE) {
        return fat_vol_dir_read(dh - SD_FD_BASE, out);
    }
    if (dh < 0 || dh >= MAX_DIRS || !s_dirs[dh]) {
        return HAL_FS_EINVAL;
    }
    struct dirent *de;
    while ((de = readdir(s_dirs[dh])) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0 ||
            strlen(de->d_name) >= HAL_FS_NAME_MAX) {
            continue;
        }
        snprintf(out->name, sizeof(out->name), "%.63s", de->d_name);
        /* stat() by path, not fstatat()/d_type: those are missing on Windows (MinGW). */
        char full[sizeof(s_dir_path[0]) + 260];
        struct stat st;
        snprintf(full, sizeof(full), "%s/%s", s_dir_path[dh], de->d_name);
        bool ok = stat(full, &st) == 0;
        out->is_dir = ok && S_ISDIR(st.st_mode);
        out->size = ok && !out->is_dir ? (uint32_t)st.st_size : 0;
        out->mtime = ok ? (uint32_t)st.st_mtime : 0;
        return 1;
    }
    return 0;
}

void hal_fs_dir_close(int dh)
{
    if (dh >= SD_FD_BASE) {
        fat_vol_dir_close(dh - SD_FD_BASE);
        return;
    }
    if (dh >= 0 && dh < MAX_DIRS && s_dirs[dh]) {
        closedir(s_dirs[dh]);
        s_dirs[dh] = NULL;
    }
}

void fs_posix_share_card(bool shared)
{
    s_card_shared = shared;
}

bool fs_posix_card_shared(void)
{
    return s_card_shared;
}

bool fs_posix_set_card(bool present)
{
    if (s_img) {
        return false; /* image mode: not supported */
    }
    char in[600], out[600];
    snprintf(in, sizeof(in), "%s/sd", s_root);
    snprintf(out, sizeof(out), "%s/sd-removed", s_root);
    if (present == hal_fs_mounted("/sd")) {
        return true;
    }
    return present ? rename(out, in) == 0 || mkdir(in, 0755) == 0 : rename(in, out) == 0;
}
