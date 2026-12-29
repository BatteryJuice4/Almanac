/*
 * pkg.h — third-party app packages.
 *
 * A package is a folder "<id>.pda" holding:
 *   main.lua       the app (returns its table of entry points; see sdk/README.md), or
 *   app.bin        a native app ("native": "app.bin" in the manifest; pda_native.h),
 *                  with app.so beside it for the simulator
 *   manifest.json  {"name": "Hello", "version": "1.0", "api": 1, "author": "...",
 *                   "categories": ["Games"], "languages": ["en", "de"],
 *                   "names": {"de": "Hallo"}}
 *   lang/<tag>.txt string files, one per language listed (os/lang.h, docs/unicode.md)
 *   icon.pbm       optional launcher icon, 1-bit PBM (P1 or P4), up to 32x32
 *   *.lua, ...     modules for require(), data files (read-only for the app)
 * `id` is 1-24 characters of a-z, 0-9, '-', '_'. A package is installed by putting it in
 * the card's PDA/apps/ folder (over USB sync, or a card reader): every valid package
 * there appears in the launcher. There is no set number of apps: the list is kept in
 * PSRAM (hal_pkg_area(), room for about 2,900). Apps that need a newer API are skipped. An app's own
 * files are in PDA/appdata/<id>/ and are deleted with it (Delete App).
 */
#ifndef PDA_OS_PKG_H
#define PDA_OS_PKG_H

#include <stdbool.h>
#include <stdint.h>

#include "os/json.h"
#include "os/lang.h"
#include "os/os.h"
#include "pda.h"

#define PKG_DIR    "/sd/PDA/apps"
#define PKG_ID_MAX 24
#define PKG_ICON   32
#define PKG_QR_MAX      4  /* kinds in "qr" */
#define PKG_QR_KIND_MAX 31
#define PKG_OPENS_MAX   96 /* "opens": up to 8 schemes and extensions, '\n' between */

typedef struct {
    char id[PKG_ID_MAX + 1];
    char name[32];
    char version[16];
    char author[32];
    uint16_t api;
    bool any_screen; /* "screen": "any": the app lays itself out for any app area */
    char native[16]; /* "native": "app.bin" (revision 4): a native app; "" = Lua */
    /* "categories": the launcher categories it belongs in, best first, '\n' between */
    char categories[PDA_CATS_MAX * (PDA_CAT_NAME_MAX + 1)];
    bool has_settings; /* "settings": a page in Settings > App Settings (os/appset.h) */
    bool net;          /* "net": true (revision 29): it may ask to use the network */
    bool records;      /* "records": true (revision 31): it may ask for the apps' records */
    bool tracks;       /* "tracks": true (revision 32): it may ask to read the GPS tracks */
    bool mic;          /* "mic": true (revision 39): it may ask to hear the microphone */
    bool ble;          /* "bluetooth": true (revision 50): it may ask to use Bluetooth LE */
    bool background;   /* "background": true (revision 44): it may ask to run while off */
    bool opens;         /* "opens": ["https:", ".ipuz"] (revision 45): pkg_read_opens */
    bool receives_text; /* "receives": ["text"] (revision 45): Send To offers it */
    bool find;         /* "find": [...] (revision 41): Find looks in its files */
    /* "uses": {"location": "needed", "camera": "optional"} (revision 37): sets of
     * HAL_FEAT(PDA_FEAT_*) bits. Names this system does not know are left out. */
    uint32_t needs, uses;
    /* "languages" (revision 33): the one it shows for the user's list (os/lang.h), and its
     * default (the first listed; "en" without the key). Worked out when the packages are
     * read, as is `name` from "names": the language changing rescans them. */
    char lang[LANG_TAG_MAX + 1];
    char lang_default[LANG_TAG_MAX + 1];
    uint8_t lang_count; /* languages listed (0: the key is missing) */
} pkg_info_t;

typedef struct {
    os_app_t app; /* name = id, title = manifest name */
    pkg_info_t info;
    bool has_icon;
    uint32_t bytes; /* the package's files, added up (launcher: sort by size) */
    uint8_t icon[PKG_ICON * PKG_ICON / 8]; /* 1 bit per pixel, rows of 4 bytes */
} pkg_t;

/* The runtimes that run packages, Lua (lua/lua_rt.c) and native (os/native_rt.c); set
 * before pkg_scan(). */
void pkg_set_runtime(void (*start)(void), void (*handle)(const evt_t *e), void (*stop)(void));
void pkg_set_native_runtime(void (*start)(void), void (*handle)(const evt_t *e),
                            void (*stop)(void));
/* A native package's file for the simulator: "app.bin" -> "app.so". */
void pkg_native_host_name(const char *native, char *out, int cap);

/* Reads the installed packages (at boot, after a delete, after a sync). */
void pkg_scan(void);
/* Rescans if the card came or went since the last scan, or after pkg_invalidate().
 * True if it rescanned. */
bool pkg_refresh(void);
/* The card's contents may have changed (USB sync): the next pkg_refresh() rescans. */
void pkg_invalidate(void);
int pkg_count(void);
/* How many apps the list has room for (hal_pkg_area()). */
int pkg_capacity(void);
const pkg_t *pkg_get(int i);
/* The package behind a launcher entry, or NULL for built-in apps. */
const pkg_t *pkg_of(const os_app_t *app);
const pkg_t *pkg_find(const char *id);
/* A 1-bit PBM (P1 text or P4 binary) up to 32x32, as the icon (centred): false if it isn't
 * one. The longest icon file read is PKG_PBM_MAX bytes. */
#define PKG_PBM_MAX 1200
bool pkg_icon_from_pbm(const uint8_t *pbm, int n, uint8_t icon[PKG_ICON * PKG_ICON / 8]);
/* Draws a package's 32x32 icon (or a generic one). False if `app` is not a package. */
bool pkg_draw_icon(const os_app_t *app, int x, int y, bool selected);
/* "/sd/PDA/apps/<id>.pda" */
void pkg_dir(const char *id, char *out, int cap);

/* Reads <dir>/manifest.json; false if missing or invalid. `id` comes from the caller. */
bool pkg_read_manifest(const char *dir, const char *id, pkg_info_t *out);
bool pkg_valid_id(const char *id);
/* The manifest's "qr" (revision 5, docs/qr.md): the KINDs of ALMANAC: codes the app
 * opens, '\n' between, "*" for any; read from the card when a code arrives (not kept in
 * the list). out: PKG_QR_MAX * (PKG_QR_KIND_MAX + 1) bytes. "" if none. */
void pkg_read_qr(const char *id, char *out, int cap);
/* The manifest's "find" (revision 41, os/find.h): patterns of file names, as above. */
void pkg_read_find(const char *id, char *out, int cap);
/* Finds the key `want` (15 bytes at most) in the app's manifest: true with j at its value.
 * j reads os/appset.c's manifest buffer: done with it before that is used again. */
bool pkg_manifest_key(const char *id, const char *want, json_t *j);
/* The manifest's "opens" (revision 45, os/open.h): schemes and extensions, a line each;
 * out: PKG_OPENS_MAX bytes. "" if none. */
void pkg_read_opens(const char *id, char *out, int cap);
/* True if `name` may be a launcher category (1-20 characters, no control characters or
 * spaces at either end, not "All" or "Unfiled"). */
bool pkg_category_ok(const char *name);

/* Reads a manifest's (or a store list's) "uses" object, adding HAL_FEAT bits. */
void pkg_read_uses(json_t *j, uint32_t *needs, uint32_t *uses);
/* Tells the user what a package that just opened needs and this device does not have now
 * ("Where needs GPS. Plug in a GPS module."). Nothing if all is there. */
void pkg_tell_missing(const pkg_t *p);

/* Deletes a folder and everything in it (or a file). 0, or a HAL_FS_E* error. */
int pkg_remove_tree(const char *path);
/* Puts the package folder `staged` (inside PKG_DIR, its manifest already read) in place as
 * app `id`, replacing an installed copy; a failure puts the old copy back. Then rescans. */
bool pkg_swap_in(const char *staged, const char *id);
/* Called at the start of every pkg_scan (the OS installs dropped .pda files with it:
 * os/pkgzip.c); NULL for none. */
void pkg_set_scan_hook(int (*hook)(void));
/* Deletes the installed app and its data folder. */
int pkg_remove(const char *id);

#endif /* PDA_OS_PKG_H */
