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
#include "os/appnet.h"
#include "os/gps.h"
#include "os/os.h"
#include "os/pda_rt.h"
#include "os/pkg.h"
#include "pda.h"
#include "ui/form.h"

#define TAG "docs"

/* ---- Permission ------------------------------------------------------------------------ */

static char s_checked_id[PKG_ID_MAX + 1];
static bool s_manifest_ok;

int pda_tracks_perm(const char *id)
{
    char v[4];
    return appnet_kv_get(PDA_TRACKS_PERM_FILE, id, v, sizeof(v)) ? v[0] == '1' : -1;
}

void pda_tracks_set_perm(const char *id, int allowed)
{
    appnet_kv_put(PDA_TRACKS_PERM_FILE, id, allowed < 0 ? NULL : allowed ? "1" : "0", 1000);
}

void pda_docread_app_stopped(void)
{
    s_checked_id[0] = '\0';
}

/* May the running app read the tracks? Asks the user the first time. */
static bool tracks_allowed(void)
{
    const char *id = pda_rt_id();
    if (!id[0]) {
        return false;
    }
    if (strcmp(s_checked_id, id) != 0) {
        char dir[HAL_FS_PATH_MAX];
        pkg_info_t info;
        if (pda_rt_package_dir()[0]) {
            snprintf(dir, sizeof(dir), "%s", pda_rt_package_dir());
        } else {
            pkg_dir(id, dir, sizeof(dir));
        }
        s_manifest_ok = pkg_read_manifest(dir, id, &info) && info.tracks;
        snprintf(s_checked_id, sizeof(s_checked_id), "%s", id);
        if (!s_manifest_ok) {
            LOG_W(TAG, "%s: no \"tracks\": true in its manifest", id);
        }
    }
    if (!s_manifest_ok) {
        return false;
    }
    int v = pda_tracks_perm(id);
    if (v < 0) {
        if (os_background()) {
            return false;
        }
        const pkg_t *p = pkg_find(id);
        char msg[200];
        snprintf(msg, sizeof(msg),
                 "Let %s read your GPS tracks? They show where you have been. You can change "
                 "this in the app's Info.",
                 p && p->info.name[0] ? p->info.name : id);
        v = ui_alert(UI_ALERT_CONFIRM, "GPS Tracks", msg, "Allow|Don't Allow") == 0;
        pda_tracks_set_perm(id, v);
        LOG_I(TAG, "%s: tracks %s by the user", id, v ? "allowed" : "refused");
    }
    return v > 0;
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
        if (!tracks_allowed()) {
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
