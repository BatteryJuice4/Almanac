/* beam_app.c — packing a card app into a beam and installing one (see beam_app.h). */
#include "os/beam_app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/pkg.h"
#include "ui/form.h"

#define TAG "beamapp"

#define INCOMING PKG_DIR "/.incoming"
#define OUTGOING PKG_DIR "/.replaced"

typedef struct {
    char *out;
    int cap, len, files;
    bool bad;
} pack_t;

static void pack_dir(pack_t *p, const char *dir, const char *rel, int depth)
{
    int dh = hal_fs_dir_open(dir);
    if (dh < 0) {
        p->bad = true;
        return;
    }
    hal_fs_entry_t e;
    /* Names first: reading a file while the folder is open is fine on both file systems,
     * but recursing is not, so folders are done after. */
    char subs[8][HAL_FS_NAME_MAX];
    int nsubs = 0;
    while (!p->bad && hal_fs_dir_read(dh, &e) == 1) {
        if (e.name[0] == '.') {
            continue; /* hidden: never part of the app */
        }
        char path[HAL_FS_PATH_MAX], r[HAL_FS_PATH_MAX];
        if ((size_t)snprintf(path, sizeof(path), "%s/%s", dir, e.name) >= sizeof(path) ||
            (size_t)snprintf(r, sizeof(r), "%s%s%s", rel, rel[0] ? "/" : "", e.name) >=
                sizeof(r)) {
            p->bad = true;
            break;
        }
        if (e.is_dir) {
            if (depth + 1 >= BEAM_APP_DEPTH || nsubs == 8) {
                p->bad = true;
                break;
            }
            snprintf(subs[nsubs++], sizeof(subs[0]), "%s", e.name);
            continue;
        }
        if (++p->files > BEAM_APP_FILES) {
            p->bad = true;
            break;
        }
        char head[HAL_FS_PATH_MAX + 32];
        int h = snprintf(head, sizeof(head), "file: %s %lu\n", r, (unsigned long)e.size);
        if (p->len + h + (int)e.size + 1 > p->cap) {
            p->bad = true;
            break;
        }
        memcpy(p->out + p->len, head, (size_t)h);
        p->len += h;
        int fd = hal_fs_open(path, HAL_FS_READ);
        int n = fd >= 0 ? hal_fs_read(fd, p->out + p->len, (int)e.size) : -1;
        if (fd >= 0) {
            hal_fs_close(fd);
        }
        if (n != (int)e.size) {
            p->bad = true;
            break;
        }
        p->len += n;
        p->out[p->len++] = '\n';
    }
    hal_fs_dir_close(dh);
    for (int i = 0; i < nsubs && !p->bad; i++) {
        char path[HAL_FS_PATH_MAX], r[HAL_FS_PATH_MAX];
        if ((size_t)snprintf(path, sizeof(path), "%s/%s", dir, subs[i]) >= sizeof(path) ||
            (size_t)snprintf(r, sizeof(r), "%s%s%s", rel, rel[0] ? "/" : "", subs[i]) >=
                sizeof(r)) {
            p->bad = true;
            break;
        }
        pack_dir(p, path, r, depth + 1);
    }
}

int beam_app_pack(const char *dir, char *out, int cap)
{
    pack_t p = {out, cap, 0, 0, false};
    pack_dir(&p, dir, "", 0);
    return p.bad ? -1 : p.len;
}

/* A path in a body: parts of printable characters, none starting with '.', not too deep. */
static bool path_ok(const char *s, int n)
{
    if (n <= 0 || n >= HAL_FS_PATH_MAX - (int)sizeof(INCOMING) - 2) {
        return false;
    }
    int depth = 0;
    bool start = true;
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '/') {
            if (start || ++depth >= BEAM_APP_DEPTH) {
                return false; /* empty part, or too deep */
            }
            start = true;
            continue;
        }
        if (c < ' ' || c == '\\' || c == ':' || (start && c == '.')) {
            return false;
        }
        start = false;
    }
    return !start;
}

/* The next entry from *pos: its path (n bytes at *path) and data. False at the end or
 * on a fault (*bad set). */
static bool next_file(const char *body, int len, int *pos, const char **path, int *plen,
                      const char **data, int *dlen, bool *bad)
{
    *bad = false;
    if (*pos >= len) {
        return false;
    }
    const char *p = body + *pos, *end = body + len;
    const char *nl = memchr(p, '\n', (size_t)(end - p));
    if (!nl || nl - p < 9 || memcmp(p, "file: ", 6) != 0) {
        *bad = true;
        return false;
    }
    const char *sp = nl;
    while (sp > p + 6 && sp[-1] != ' ') {
        sp--;
    }
    if (sp <= p + 7) {
        *bad = true;
        return false;
    }
    long size = 0;
    for (const char *q = sp; q < nl; q++) {
        if (*q < '0' || *q > '9' || size > HAL_BT_BEAM_MAX) {
            *bad = true;
            return false;
        }
        size = size * 10 + (*q - '0');
    }
    if (sp == nl || nl + 1 + size + 1 > end || nl[1 + size] != '\n') {
        *bad = true;
        return false;
    }
    *path = p + 6;
    *plen = (int)(sp - 1 - (p + 6));
    *data = nl + 1;
    *dlen = (int)size;
    *pos = (int)(nl + 1 + size + 1 - body);
    if (!path_ok(*path, *plen)) {
        *bad = true;
        return false;
    }
    return true;
}

bool beam_app_check(const char *body, int len)
{
    int pos = 0, files = 0, plen, dlen;
    const char *path, *data;
    bool bad, manifest = false;
    while (next_file(body, len, &pos, &path, &plen, &data, &dlen, &bad)) {
        if (++files > BEAM_APP_FILES) {
            return false;
        }
        if (plen == 13 && !memcmp(path, "manifest.json", 13)) {
            manifest = true;
        }
    }
    return !bad && manifest;
}

bool beam_app_unpack(const char *body, int len, const char *dir)
{
    if (!beam_app_check(body, len) || hal_fs_mkdir(dir) < 0) {
        return false;
    }
    int pos = 0, plen, dlen;
    const char *path, *data;
    bool bad;
    while (next_file(body, len, &pos, &path, &plen, &data, &dlen, &bad)) {
        char full[HAL_FS_PATH_MAX];
        snprintf(full, sizeof(full), "%s/%.*s", dir, plen, path);
        for (char *s = full + strlen(dir) + 1; *s; s++) { /* its folders */
            if (*s == '/') {
                *s = '\0';
                int rc = hal_fs_mkdir(full);
                *s = '/';
                if (rc < 0 && rc != HAL_FS_EEXIST) {
                    return false;
                }
            }
        }
        int fd = hal_fs_open(full, HAL_FS_WRITE);
        if (fd < 0) {
            return false;
        }
        bool ok = hal_fs_write(fd, data, dlen) == dlen;
        if (hal_fs_close(fd) < 0 || !ok) {
            return false;
        }
    }
    return !bad;
}

void beam_app_question(const beam_info_t *in, const char *from, char *out, int cap)
{
    const char *name = in->title[0] ? in->title : in->id;
    const pkg_t *old = pkg_valid_id(in->id) ? pkg_find(in->id) : NULL;
    if (old) {
        snprintf(out, (size_t)cap, "Replace %.24s %.12s with %.12s from %.24s? Its data is kept.",
                 old->info.name, old->info.version[0] ? old->info.version : "",
                 in->version[0] ? in->version : "another copy", from);
    } else {
        snprintf(out, (size_t)cap, "Install the app \"%.24s\"%s%.12s from %.24s?", name,
                 in->version[0] ? " " : "", in->version, from);
    }
}

static bool fail(const char *msg)
{
    pkg_remove_tree(INCOMING);
    ui_alert(UI_ALERT_ERROR, beam_alert_title(), msg, "OK");
    return false;
}

bool beam_app_store(const char *body, int len)
{
    const beam_info_t *in = beam_incoming();
    if (!pkg_valid_id(in->id)) {
        return fail("The app's name is not one this device accepts.");
    }
    hal_fs_mkdir("/sd/PDA");
    hal_fs_mkdir(PKG_DIR);
    pkg_remove_tree(INCOMING); /* left by an earlier try */
    pkg_remove_tree(OUTGOING);
    if (!beam_app_unpack(body, len, INCOMING)) {
        return fail("The app could not be saved on the memory card.");
    }
    pkg_info_t info;
    if (!pkg_read_manifest(INCOMING, in->id, &info)) {
        return fail("The app that arrived is damaged or not for this device.");
    }
    char dir[HAL_FS_PATH_MAX];
    pkg_dir(in->id, dir, sizeof(dir));
    hal_fs_entry_t st;
    bool had = hal_fs_stat(dir, &st) == 0;
    if (had && hal_fs_rename(dir, OUTGOING) < 0) {
        return fail("The installed copy could not be replaced.");
    }
    if (hal_fs_rename(INCOMING, dir) < 0) {
        if (had) {
            hal_fs_rename(OUTGOING, dir); /* the old one back */
        }
        return fail("The app could not be installed.");
    }
    if (had) {
        pkg_remove_tree(OUTGOING);
    }
    pkg_invalidate();
    pkg_refresh();
    LOG_I(TAG, "installed %s %s (%d bytes)", in->id, info.version, len);
    return true;
}
