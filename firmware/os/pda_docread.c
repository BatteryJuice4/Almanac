/*
 * pda_docread.c — pda.h revision 32: card apps read the card's document folders, a part
 * at a time (docs/decisions.md 2026-12-09): books (PDA/books/), maps made on a computer
 * (PDA/maps/) and the GPS app's tracks (PDA/tracks/). Read only; a folder's own files,
 * not hidden ones or subfolders. Revision 53: music (PDA/music/) and podcasts (PDA/podcasts/)
 * with up to three folders in a name, listed once into the app's memory (sorted) when index 0
 * is asked for; podcast episodes can be removed.
 *
 * Tracks are where the user has been: the manifest's "tracks": true, then the user's
 * answer, asked once and kept in /flash/trackperm.txt (the app's Info changes it).
 */
#include "os/pda_docread.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "hal.h"
#include "os/app_perm.h"
#include "os/gps.h"
#include "os/media.h"
#include "os/pda_rt.h"
#include "os/pkg.h"
#include "pda.h"

#define TAG "docs"

/* ---- Permission ------------------------------------------------------------------------ */

static bool asks(const pkg_info_t *info)
{
    return info->tracks;
}

static const app_perm_t s_perm = {
    "tracks", PDA_TRACKS_PERM_FILE, "GPS Tracks",
    "Allow %s to read your GPS tracks? They show where you've been. You can change this later in the app's Info.",
    asks};

int pda_tracks_perm(const char *id)
{
    return app_perm_get(&s_perm, id);
}

void pda_tracks_set_perm(const char *id, int allowed)
{
    app_perm_set(&s_perm, id, allowed);
}

/* ---- Reading --------------------------------------------------------------------------- */

static int map_fs(int rc)
{
    switch (rc) {
    case HAL_FS_ENOENT:
        return PDA_E_NOENT;
    case HAL_FS_EINVAL:
        return PDA_E_INVAL;
    case HAL_FS_EMFILE:
        return PDA_E_LIMIT;
    default:
        return rc < 0 ? PDA_E_IO : rc;
    }
}

/* The kind's folder, or NULL (PDA_E_INVAL / PDA_E_DENIED in *err). */
static const char *kind_dir(int kind, int *err)
{
    *err = PDA_E_INVAL;
    switch (kind) {
    case PDA_DOC_BOOK:
        return "/sd/PDA/books";
    case PDA_DOC_MAP:
        return "/sd/PDA/maps";
    case PDA_DOC_TRACK:
        if (!app_perm_allowed(&s_perm)) {
            *err = PDA_E_DENIED;
            return NULL;
        }
        return GPS_TRACK_DIR;
    case PDA_DOC_MUSIC:
        return MEDIA_MUSIC_DIR;
    case PDA_DOC_PODCAST:
        return MEDIA_PODCAST_DIR;
    case PDA_DOC_AUDIOBOOK:
        return MEDIA_BOOK_DIR;
    default:
        return NULL;
    }
}

/* A file name as listed: no folders, no hidden files, nothing half-written. */
static bool name_ok(const char *name)
{
    size_t n = name ? strlen(name) : 0;
    if (n == 0 || n > 120 || name[0] == '.' || name[n - 1] == '~') {
        return false;
    }
    for (const char *c = name; *c; c++) {
        if (*c == '/' || *c == '\\' || (unsigned char)*c < 32) {
            return false;
        }
    }
    return true;
}

static bool deep_kind(int kind)
{
    return kind == PDA_DOC_MUSIC || kind == PDA_DOC_PODCAST || kind == PDA_DOC_AUDIOBOOK;
}

/* "Folder/Folder/file": each part a name as listed, at most DEEP_MAX folders. */
#define DEEP_MAX 3
static bool deep_name_ok(const char *name)
{
    size_t n = name ? strlen(name) : 0;
    if (n == 0 || n > 200) {
        return false;
    }
    char part[128];
    int parts = 0;
    for (const char *p = name;;) {
        const char *slash = strchr(p, '/');
        size_t l = slash ? (size_t)(slash - p) : strlen(p);
        if (l == 0 || l >= sizeof(part) || ++parts > DEEP_MAX + 1) {
            return false;
        }
        memcpy(part, p, l);
        part[l] = '\0';
        if (!name_ok(part)) {
            return false;
        }
        if (!slash) {
            return true;
        }
        p = slash + 1;
    }
}

static int doc_path(int kind, const char *name, char *out, size_t cap)
{
    int err;
    const char *dir = kind_dir(kind, &err);
    if (!dir) {
        return err;
    }
    if (!(deep_kind(kind) ? deep_name_ok(name) : name_ok(name)) ||
        snprintf(out, cap, "%s/%s", dir, name) >= (int)cap) {
        return PDA_E_INVAL;
    }
    if (!hal_fs_mounted("/sd")) {
        return PDA_E_NOENT;
    }
    return 0;
}

/* ---- Music and podcasts: the whole tree, listed once ---------------------------------- */

#define LIST_POOL  (256 * 1024)
#define LIST_MAX   4000
#define DIRS_MAX   512

static struct {
    int kind; /* 0: none listed */
    char *pool;
    uint32_t *at;
    int n, used;
} s_list;

void pda_docread_app_stopped(void)
{
    memset(&s_list, 0, sizeof(s_list)); /* the app's memory goes next */
}

static bool media_file(const char *name)
{
    static const char *const ends[] = {".mp3", ".opus", ".ogg", ".wav"};
    size_t n = strlen(name);
    for (size_t i = 0; i < sizeof(ends) / sizeof(ends[0]); i++) {
        size_t e = strlen(ends[i]);
        if (n > e && !strcasecmp(name + n - e, ends[i])) {
            return true;
        }
    }
    return false;
}

static int cmp_names(const void *a, const void *b)
{
    return strcasecmp(s_list.pool + *(const uint32_t *)a, s_list.pool + *(const uint32_t *)b);
}

/* Lists every music file under dir into s_list (folders first gathered, then read: one
 * folder open at a time). */
static int list_tree(int kind, const char *dir)
{
    if (!s_list.pool) {
        s_list.pool = pda_malloc(LIST_POOL);
        s_list.at = pda_malloc(LIST_MAX * sizeof(uint32_t));
        if (!s_list.pool || !s_list.at) {
            pda_free(s_list.pool);
            pda_free(s_list.at);
            s_list.pool = NULL;
            s_list.at = NULL;
            return PDA_E_NOMEM;
        }
    }
    char(*dirs)[160] = pda_malloc(DIRS_MAX * 160);
    uint8_t *depth = pda_malloc(DIRS_MAX);
    if (!dirs || !depth) {
        pda_free(dirs);
        pda_free(depth);
        return PDA_E_NOMEM;
    }
    s_list.kind = kind;
    s_list.n = s_list.used = 0;
    int nd = 1, rc = 0;
    dirs[0][0] = '\0';
    depth[0] = 0;
    for (int d = 0; d < nd && rc >= 0; d++) {
        char path[HAL_FS_PATH_MAX];
        snprintf(path, sizeof(path), "%s%s%s", dir, dirs[d][0] ? "/" : "", dirs[d]);
        int dh = hal_fs_dir_open(path);
        if (dh < 0) {
            if (d == 0 && dh != HAL_FS_ENOENT) {
                rc = map_fs(dh);
            }
            continue;
        }
        hal_fs_entry_t e;
        int r;
        while ((r = hal_fs_dir_read(dh, &e)) == 1) {
            if (!name_ok(e.name)) {
                continue;
            }
            char rel[200];
            if (snprintf(rel, sizeof(rel), "%s%s%s", dirs[d], dirs[d][0] ? "/" : "", e.name) >=
                (int)sizeof(rel)) {
                continue;
            }
            if (e.is_dir) {
                size_t rl = strlen(rel);
                if (depth[d] < DEEP_MAX && nd < DIRS_MAX && rl < 160) {
                    memcpy(dirs[nd], rel, rl + 1);
                    depth[nd++] = (uint8_t)(depth[d] + 1);
                }
            } else if (media_file(e.name) && s_list.n < LIST_MAX) {
                int l = (int)strlen(rel) + 1;
                if (s_list.used + l > LIST_POOL) {
                    break;
                }
                s_list.at[s_list.n++] = (uint32_t)s_list.used;
                memcpy(s_list.pool + s_list.used, rel, (size_t)l);
                s_list.used += l;
            }
        }
        hal_fs_dir_close(dh);
        if (r < 0 && d == 0) {
            rc = map_fs(r);
        }
    }
    pda_free(dirs);
    pda_free(depth);
    qsort(s_list.at, (size_t)s_list.n, sizeof(uint32_t), cmp_names);
    LOG_I(TAG, "%s: %d files", dir, s_list.n);
    return rc;
}

int pda_doc_list(int kind, int index, char *name, int cap)
{
    if (!name || cap < 1 || index < 0) {
        return PDA_E_INVAL;
    }
    name[0] = '\0';
    int err;
    const char *dir = kind_dir(kind, &err);
    if (!dir) {
        return err;
    }
    if (!hal_fs_mounted("/sd")) {
        return PDA_E_NOENT;
    }
    if (deep_kind(kind)) {
        if (index == 0 || s_list.kind != kind) {
            int rc = list_tree(kind, dir);
            if (rc < 0) {
                s_list.kind = 0;
                return rc;
            }
        }
        if (index >= s_list.n) {
            return 0;
        }
        const char *n = s_list.pool + s_list.at[index];
        if ((int)strlen(n) >= cap) {
            return PDA_E_INVAL;
        }
        snprintf(name, (size_t)cap, "%s", n);
        return 1;
    }
    int dh = hal_fs_dir_open(dir);
    if (dh == HAL_FS_ENOENT) {
        return 0;
    }
    if (dh < 0) {
        return map_fs(dh);
    }
    hal_fs_entry_t e;
    int rc, found = 0;
    while ((rc = hal_fs_dir_read(dh, &e)) == 1) {
        if (e.is_dir || !name_ok(e.name)) {
            continue;
        }
        if (index-- == 0) {
            if ((int)strlen(e.name) >= cap) {
                rc = HAL_FS_EINVAL;
                break;
            }
            snprintf(name, (size_t)cap, "%s", e.name);
            found = 1;
            break;
        }
    }
    hal_fs_dir_close(dh);
    return rc < 0 ? map_fs(rc) : found;
}

int pda_doc_size(int kind, const char *name)
{
    char p[HAL_FS_PATH_MAX];
    int rc = doc_path(kind, name, p, sizeof(p));
    if (rc < 0) {
        return rc;
    }
    hal_fs_entry_t e;
    rc = hal_fs_stat(p, &e);
    if (rc < 0) {
        return map_fs(rc);
    }
    return e.is_dir ? PDA_E_NOENT : (int)e.size;
}

int pda_doc_read(int kind, const char *name, uint32_t offset, void *buf, int cap)
{
    char p[HAL_FS_PATH_MAX];
    if (!buf || cap < 0) {
        return PDA_E_INVAL;
    }
    int rc = doc_path(kind, name, p, sizeof(p));
    if (rc < 0) {
        return rc;
    }
    int fd = hal_fs_open(p, HAL_FS_READ);
    if (fd < 0) {
        return map_fs(fd);
    }
    int n = 0;
    if (offset > 0) {
        int32_t at = hal_fs_seek(fd, offset);
        if (at < 0 || (uint32_t)at != offset) {
            hal_fs_close(fd);
            return at < 0 ? map_fs(at) : 0; /* past the end */
        }
    }
    n = hal_fs_read(fd, buf, cap);
    hal_fs_close(fd);
    return map_fs(n);
}

int pda_doc_remove(int kind, const char *name)
{
    if (kind != PDA_DOC_PODCAST) {
        return PDA_E_INVAL; /* the user's music is the user's to delete */
    }
    char p[HAL_FS_PATH_MAX];
    int rc = doc_path(kind, name, p, sizeof(p));
    if (rc < 0) {
        return rc;
    }
    if (!strcmp(media_path(), p) && media_has_queue()) {
        media_stop(); /* never pull a file from under the player */
    }
    rc = hal_fs_remove(p);
    if (rc == 0 && s_list.kind == kind) {
        s_list.kind = 0; /* listed again next time */
    }
    return map_fs(rc);
}
