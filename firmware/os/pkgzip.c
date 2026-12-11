/* pkgzip.c — one-file app packages (see pkgzip.h, docs/store.md). */
#include "os/pkgzip.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/os.h"
#include "os/pkg.h"
#include "os/zip.h"

#define TAG "pkgzip"

#define INCOMING PKG_DIR "/.incoming"

typedef struct {
    inflate_t inf;
    uint8_t dir[PKGZIP_WORK_SIZE - sizeof(inflate_t)];
} work_t;

_Static_assert(sizeof(work_t) <= PKGZIP_WORK_SIZE, "PKGZIP_WORK_SIZE");
_Static_assert(PKGZIP_WORK_SIZE - sizeof(inflate_t) >= 65557u, "zip_open needs 65,557 bytes");

const char *pkgzip_error(int rc)
{
    switch (rc) {
    case PKGZIP_OK: return "installed";
    case PKGZIP_EOPEN: return "the file could not be read";
    case PKGZIP_EFORMAT: return "the file is damaged or not an app package";
    case PKGZIP_ENAME: return "a file in the package has a name this device refuses";
    case PKGZIP_EBIG: return "the package is too big";
    case PKGZIP_EMANIFEST: return "the app is damaged or not for this device";
    case PKGZIP_EWRITE: return "the memory card refused to save it";
    case PKGZIP_EID: return "the app's name is not one this device accepts";
    default: return "there was not enough memory";
    }
}

/* The length of a top folder "<x>.pda/" every entry shares, else 0. */
static int top_folder(const zip_t *z)
{
    uint32_t pos = 0;
    zip_entry_t e;
    int top = -1;
    const char *first = NULL;
    while (zip_next(z, &pos, &e)) {
        const char *slash = memchr(e.name, '/', (size_t)e.name_n);
        int n = slash ? (int)(slash - e.name) + 1 : 0;
        if (top < 0) {
            top = n;
            first = e.name;
        } else if (n != top || (n && memcmp(first, e.name, (size_t)n) != 0)) {
            return 0;
        }
    }
    if (top < 5 || memcmp(first + top - 5, ".pda/", 5) != 0) {
        return 0;
    }
    return top;
}

/* A name's rules (pkgzip.h); a folder entry (ending '/') is fine and skipped. */
static bool name_ok(const char *s, int n)
{
    if (n <= 0 || n >= HAL_FS_PATH_MAX - (int)sizeof(INCOMING) - 2) {
        return false;
    }
    int depth = 0;
    bool start = true;
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '/') {
            if (start || ++depth > PKGZIP_DEPTH) {
                return false;
            }
            start = true;
            continue;
        }
        if (c < ' ' || c == 0x7f || c == '\\' || c == ':' || (start && c == '.')) {
            return false;
        }
        start = false;
    }
    return true;
}

static int open_checked(zip_t *z, const char *path, work_t *w, int *skip, unsigned *bytes,
                        unsigned *files)
{
    int rc = zip_open(z, path, w->dir, sizeof(w->dir));
    if (rc == ZIP_EOPEN) {
        return PKGZIP_EOPEN;
    }
    if (rc < 0) {
        return PKGZIP_EFORMAT;
    }
    *skip = top_folder(z);
    uint32_t pos = 0, total = 0;
    unsigned n = 0;
    bool manifest = false;
    zip_entry_t e;
    while (zip_next(z, &pos, &e)) {
        const char *name = e.name + *skip;
        int len = e.name_n - *skip;
        if (len == 0) {
            continue; /* the top folder itself */
        }
        if (!name_ok(name, len)) {
            zip_close(z);
            return PKGZIP_ENAME;
        }
        if (name[len - 1] == '/') {
            continue;
        }
        if ((e.method != 0 && e.method != 8) || (e.flags & 1)) {
            zip_close(z);
            return PKGZIP_EFORMAT;
        }
        if (++n > PKGZIP_FILES || e.usize > PKGZIP_MAX_BYTES || (total += e.usize) > PKGZIP_MAX_BYTES) {
            zip_close(z);
            return PKGZIP_EBIG;
        }
        if (len == 13 && memcmp(name, "manifest.json", 13) == 0) {
            manifest = true;
        }
    }
    if (bytes) {
        *bytes = total;
    }
    if (files) {
        *files = n;
    }
    if (!manifest) {
        zip_close(z);
        return PKGZIP_EMANIFEST;
    }
    return PKGZIP_OK;
}

int pkgzip_check(const char *path, void *work, size_t size, unsigned *bytes, unsigned *files)
{
    if (!work || size < sizeof(work_t)) {
        return PKGZIP_EMEMORY;
    }
    zip_t z;
    int skip;
    int rc = open_checked(&z, path, work, &skip, bytes, files);
    if (rc == PKGZIP_OK) {
        zip_close(&z);
    }
    return rc;
}

static int write_fd(void *ctx, const uint8_t *data, int n)
{
    return hal_fs_write(*(int *)ctx, data, n) == n ? 0 : -1;
}

/* Makes the folders of `full` below `base`. */
static bool make_dirs(char *full, size_t base)
{
    for (char *s = full + base + 1; *s; s++) {
        if (*s == '/') {
            *s = '\0';
            int rc = hal_fs_mkdir(full);
            *s = '/';
            if (rc < 0 && rc != HAL_FS_EEXIST) {
                return false;
            }
        }
    }
    return true;
}

static int unpack(zip_t *z, work_t *w, int skip, const char *dir)
{
    if (hal_fs_mkdir(dir) < 0) {
        return PKGZIP_EWRITE;
    }
    uint32_t pos = 0;
    zip_entry_t e;
    while (zip_next(z, &pos, &e)) {
        int len = e.name_n - skip;
        if (len == 0 || e.name[e.name_n - 1] == '/') {
            continue;
        }
        char full[HAL_FS_PATH_MAX];
        snprintf(full, sizeof(full), "%s/%.*s", dir, len, e.name + skip);
        if (!make_dirs(full, strlen(dir))) {
            return PKGZIP_EWRITE;
        }
        int fd = hal_fs_open(full, HAL_FS_WRITE);
        if (fd < 0) {
            return PKGZIP_EWRITE;
        }
        int rc = zip_extract(z, &e, &w->inf, write_fd, &fd);
        if (hal_fs_close(fd) < 0 && rc == ZIP_OK) {
            return PKGZIP_EWRITE;
        }
        if (rc != ZIP_OK) {
            return rc == INFLATE_ESTOP ? PKGZIP_EWRITE : PKGZIP_EFORMAT;
        }
    }
    return PKGZIP_OK;
}

int pkgzip_install(const char *path, const char *id, void *work, size_t size)
{
    if (!pkg_valid_id(id)) {
        return PKGZIP_EID;
    }
    if (!work || size < sizeof(work_t)) {
        return PKGZIP_EMEMORY;
    }
    work_t *w = work;
    zip_t z;
    int skip;
    int rc = open_checked(&z, path, w, &skip, NULL, NULL);
    if (rc < 0) {
        return rc;
    }
    hal_fs_mkdir("/sd/PDA");
    hal_fs_mkdir(PKG_DIR);
    pkg_remove_tree(INCOMING); /* left by an earlier try */
    rc = unpack(&z, w, skip, INCOMING);
    zip_close(&z);
    pkg_info_t info;
    if (rc == PKGZIP_OK && !pkg_read_manifest(INCOMING, id, &info)) {
        rc = PKGZIP_EMANIFEST;
    }
    if (rc == PKGZIP_OK && !pkg_swap_in(INCOMING, id)) {
        rc = PKGZIP_EWRITE;
    }
    if (rc < 0) {
        pkg_remove_tree(INCOMING);
        return rc;
    }
    LOG_I(TAG, "installed %s %s from %s", id, info.version, path);
    return PKGZIP_OK;
}

bool pkgzip_id_of(const char *name, char *id, int cap)
{
    size_t n = strlen(name);
    if (n < 5 || strcmp(name + n - 4, ".pda") != 0) {
        return false;
    }
    const char *dot = strchr(name, '.');
    int len = (int)(dot - name);
    if (len <= 0 || len >= cap) {
        return false;
    }
    memcpy(id, name, (size_t)len);
    id[len] = '\0';
    return pkg_valid_id(id);
}

int pkgzip_install_dropped(void)
{
    enum { MAX_DROPPED = 16 };
    char names[MAX_DROPPED][HAL_FS_NAME_MAX + 1];
    int found = 0;
    int dh = hal_fs_dir_open(PKG_DIR);
    if (dh < 0) {
        return 0;
    }
    hal_fs_entry_t e;
    char id[PKG_ID_MAX + 1];
    while (found < MAX_DROPPED && hal_fs_dir_read(dh, &e) == 1) {
        if (!e.is_dir && pkgzip_id_of(e.name, id, sizeof(id))) {
            snprintf(names[found++], sizeof(names[0]), "%s", e.name);
        }
    }
    hal_fs_dir_close(dh);
    if (!found) {
        return 0;
    }
    size_t mark = os_app_heap_mark();
    void *work = os_app_alloc(PKGZIP_WORK_SIZE);
    int done = 0;
    for (int i = 0; i < found && work; i++) {
        char path[HAL_FS_PATH_MAX];
        snprintf(path, sizeof(path), "%s/%s", PKG_DIR, names[i]);
        pkgzip_id_of(names[i], id, sizeof(id));
        int rc = pkgzip_install(path, id, work, PKGZIP_WORK_SIZE);
        if (rc == PKGZIP_OK) {
            hal_fs_remove(path);
            done++;
        } else {
            char failed[HAL_FS_PATH_MAX + 8];
            snprintf(failed, sizeof(failed), "%s.failed", path);
            hal_fs_remove(failed);
            hal_fs_rename(path, failed);
            LOG_W(TAG, "%s: not installed: %s", names[i], pkgzip_error(rc));
        }
    }
    os_app_heap_release(mark);
    return done;
}
