/*
 * pda_docread.c — pda.h revision 32: card apps read the card's document folders, a part
 * at a time (docs/decisions.md 2026-12-09): books (PDA/books/), maps made on a computer
 * (PDA/maps/) and the GPS app's tracks (PDA/tracks/). Read only; a folder's own files,
 * not hidden ones or subfolders.
 *
 * Tracks are where the user has been: the manifest's "tracks": true, then the user's
 * answer, asked once and kept in /flash/trackperm.txt (the app's Info changes it).
 */
#include "os/pda_docread.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/app_perm.h"
#include "os/gps.h"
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
    "Let %s read your GPS tracks? They show where you have been. You can change this in the "
    "app's Info.",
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

static int doc_path(int kind, const char *name, char *out, size_t cap)
{
    int err;
    const char *dir = kind_dir(kind, &err);
    if (!dir) {
        return err;
    }
    if (!name_ok(name) || snprintf(out, cap, "%s/%s", dir, name) >= (int)cap) {
        return PDA_E_INVAL;
    }
    if (!hal_fs_mounted("/sd")) {
        return PDA_E_NOENT;
    }
    return 0;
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
