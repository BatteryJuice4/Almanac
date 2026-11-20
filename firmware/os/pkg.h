/*
 * pkg.h — third-party app packages.
 *
 * A package is a folder "<id>.pda" holding:
 *   main.lua       the app (returns its table of entry points; see sdk/README.md)
 *   manifest.json  {"name": "Hello", "version": "1.0", "api": 1, "author": "..."}
 *   icon.pbm       optional launcher icon, 1-bit PBM (P1 or P4), up to 32x32
 *   *.lua, ...     modules for require(), data files (read-only for the app)
 * `id` is 1-24 characters of a-z, 0-9, '-', '_'. Installed packages live in
 * /flash/apps/<id>.pda and appear in the launcher; packages on the card's /sd/apps/ can
 * be installed (copied to flash) from the launcher's App menu. An app's own files are in
 * /flash/data/apps/<id>/ and are deleted with it.
 */
#ifndef PDA_OS_PKG_H
#define PDA_OS_PKG_H

#include <stdbool.h>
#include <stdint.h>

#include "os/os.h"

#define PKG_FLASH_DIR "/flash/apps"
#define PKG_CARD_DIR  "/sd/apps"
#define PKG_MAX       24
#define PKG_ID_MAX    24
#define PKG_ICON      32

typedef struct {
    char id[PKG_ID_MAX + 1];
    char name[32];
    char version[16];
    char author[32];
    uint16_t api;
} pkg_info_t;

typedef struct {
    os_app_t app; /* name = id, title = manifest name */
    pkg_info_t info;
    bool has_icon;
    uint8_t icon[PKG_ICON * PKG_ICON / 8]; /* 1 bit per pixel, rows of 4 bytes */
} pkg_t;

/* The runtime that runs packages (lua/lua_rt.c); set before pkg_scan(). */
void pkg_set_runtime(void (*start)(void), void (*handle)(const evt_t *e), void (*stop)(void));

/* Reads the installed packages (at boot and after install/remove). */
void pkg_scan(void);
int pkg_count(void);
const pkg_t *pkg_get(int i);
/* The package behind a launcher entry, or NULL for built-in apps. */
const pkg_t *pkg_of(const os_app_t *app);
const pkg_t *pkg_find(const char *id);
/* Draws a package's 32x32 icon (or a generic one). False if `app` is not a package. */
bool pkg_draw_icon(const os_app_t *app, int x, int y, bool selected);
/* "/flash/apps/<id>.pda" */
void pkg_dir(const char *id, char *out, int cap);

/* Packages on the card (/sd/apps). Returns how many were stored in `out`. */
int pkg_list_card(pkg_info_t *out, int cap);
/* Reads <dir>/manifest.json; false if missing or invalid. `id` comes from the caller. */
bool pkg_read_manifest(const char *dir, const char *id, pkg_info_t *out);
bool pkg_valid_id(const char *id);

/*
 * Copies /sd/apps/<id>.pda to flash, replacing an installed copy (its data is kept).
 * 0, or a negative HAL_FS_* code; PKG_E_API if the app needs a newer system.
 */
#define PKG_E_API (-100)
#define PKG_E_BAD (-101) /* no main.lua or a bad manifest */
int pkg_install(const char *id);
/* Deletes the installed app and its data folder. */
int pkg_remove(const char *id);

#endif /* PDA_OS_PKG_H */
