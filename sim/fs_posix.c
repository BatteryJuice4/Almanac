/*
 * fs_posix.c — storage HAL on host folders, for the simulator and the unit tests.
 *
 * /flash/... maps to <root>/flash/... and /sd/... to <root>/sd/... . The SD volume
 * counts as "mounted" when its folder exists, so a test can remove the folder to
 * simulate a missing card.
 */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "fs_posix.h"
#include "hal.h"

#define MAX_FILES 8
#define MAX_DIRS  4

static char s_root[512] = "sim-data";
static FILE *s_files[MAX_FILES];
static DIR *s_dirs[MAX_DIRS];

void fs_posix_set_root(const char *root)
{
    snprintf(s_root, sizeof(s_root), "%s", root);
}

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
    if ((size_t)snprintf(out, cap, "%s%s", s_root, path) >= cap) {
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
}

bool hal_fs_mounted(const char *volume)
{
    char p[600];
    struct stat st;
    snprintf(p, sizeof(p), "%s%s", s_root, volume);
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

int hal_fs_open(const char *path, unsigned mode)
{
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
    FILE *f = fopen(p, (mode & HAL_FS_WRITE) ? "wb" : "rb");
    if (!f) {
        return err_code();
    }
    s_files[fd] = f;
    return fd;
}

static FILE *file(int fd)
{
    return (fd >= 0 && fd < MAX_FILES) ? s_files[fd] : NULL;
}

int hal_fs_read(int fd, void *buf, int len)
{
    FILE *f = file(fd);
    if (!f || len < 0) {
        return HAL_FS_EINVAL;
    }
    size_t n = fread(buf, 1, (size_t)len, f);
    return ferror(f) ? HAL_FS_EIO : (int)n;
}

int hal_fs_write(int fd, const void *buf, int len)
{
    FILE *f = file(fd);
    if (!f || len < 0) {
        return HAL_FS_EINVAL;
    }
    size_t n = fwrite(buf, 1, (size_t)len, f);
    return n == (size_t)len ? (int)n : err_code();
}

int hal_fs_close(int fd)
{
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

int hal_fs_remove(const char *path)
{
    char p[600];
    if (path && is_volume_root(path)) {
        return HAL_FS_EINVAL;
    }
    int rc = host_path(path, p, sizeof(p));
    if (rc < 0) {
        return rc;
    }
    return remove(p) == 0 ? 0 : err_code();
}

int hal_fs_rename(const char *from, const char *to)
{
    char a[600], b[600];
    if (!from || !to || is_volume_root(from) || is_volume_root(to)) {
        return HAL_FS_EINVAL;
    }
    int rc = host_path(from, a, sizeof(a));
    if (rc < 0 || (rc = host_path(to, b, sizeof(b))) < 0) {
        return rc;
    }
    return rename(a, b) == 0 ? 0 : err_code();
}

int hal_fs_mkdir(const char *path)
{
    char p[600];
    int rc = host_path(path, p, sizeof(p));
    if (rc < 0) {
        return rc;
    }
    return mkdir(p, 0755) == 0 ? 0 : err_code();
}

int hal_fs_stat(const char *path, hal_fs_entry_t *out)
{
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
    return 0;
}

int hal_fs_dir_open(const char *path)
{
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
    return dh;
}

int hal_fs_dir_read(int dh, hal_fs_entry_t *out)
{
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
        out->is_dir = de->d_type == DT_DIR;
        out->size = 0;
        return 1;
    }
    return 0;
}

void hal_fs_dir_close(int dh)
{
    if (dh >= 0 && dh < MAX_DIRS && s_dirs[dh]) {
        closedir(s_dirs[dh]);
        s_dirs[dh] = NULL;
    }
}
