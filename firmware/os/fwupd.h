/*
 * fwupd.h — updates over Wi-Fi (docs/firmware-update.md, docs/decisions.md 2026-12-17).
 *
 * The update address (PDA_UPDATE_URL, or the one in FWUPD_URL_FILE) holds, for each device,
 * DEVICE.fwh (a signed header: os/fwimg.h) and the .fwu file it names. The service:
 *   check     fetches DEVICE.fwh, checks its signature, compares its build with this one's;
 *             by itself once a week while Wi-Fi is connected (Settings ▸ Software Update's
 *             switch, on by default), with a notification once for each new version;
 *   download  fetches the .fwu file into PDA/.cache/update.fwu, then installs it;
 *   install   any .fwu file on the card (also opened from Files; an older one after a warning,
 *             2026-12-17, user): checks the header, writes
 *             the image into the slot not running (hal_fw_*: its first sector last, so a cut
 *             never leaves a startable half), reads it back and compares its SHA-512;
 *   restart   starts the new version on trial. It keeps itself FWUPD_KEEP_MS after starting
 *             (hal_fw_keep); if it never gets there the device goes back to the old one,
 *             which then says so. Either way a notification tells what happened.
 * Nothing is installed without the key built in (fwimg_key()); an older build only from the
 * card, after the page warns that apps may need the newer system.
 */
#ifndef PDA_OS_FWUPD_H
#define PDA_OS_FWUPD_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/fwimg.h"

#define FWUPD_CACHE    "/sd/PDA/.cache/update.fwu"
#define FWUPD_URL_FILE "/flash/updurl.txt" /* one line: another update address */
#define FWUPD_NOTE     "/flash/update.txt" /* the version being started ("older": a downgrade) */
#define FWUPD_KEEP_MS  5000                /* the boot ROM gives a trial about 16 s */
#define FWUPD_EVERY_S  (7 * 24 * 3600)

typedef enum {
    FWUPD_IDLE,        /* nothing asked yet */
    FWUPD_CHECKING,
    FWUPD_CURRENT,     /* checked: this is the newest */
    FWUPD_AVAILABLE,   /* a newer version: fwupd_manifest() */
    FWUPD_DOWNLOADING, /* fwupd_progress() */
    FWUPD_WRITING,     /* into the other slot; fwupd_progress() */
    FWUPD_READY,       /* written and checked: fwupd_restart() */
    FWUPD_FAILED,      /* fwupd_error() says why */
} fwupd_state_t;

void fwupd_init(void); /* at start: keeps a new version, or notes one that went back */

/* By the user (Check Now) or by itself; false with the reason in fwupd_error(). */
bool fwupd_check(void);
bool fwupd_download(void); /* the version fwupd_check() found; only ever a newer one */
/* A .fwu file on the card. An older version than this one is installed only with older_ok:
 * without it FWUPD_OLDER comes back, so the page can warn first (fwupd_manifest() has its
 * version). Keeping an older version erases the newer one, which the boot ROM would choose. */
enum { FWUPD_REFUSED = 0, FWUPD_STARTED = 1, FWUPD_OLDER = 2 };
int fwupd_install_file(const char *path, bool older_ok);
void fwupd_cancel(void);                   /* a check or download; never a write */
void fwupd_restart(void);                  /* FWUPD_READY: into the new version */

fwupd_state_t fwupd_state(void);
const fwimg_manifest_t *fwupd_manifest(void); /* the version found or being installed */
int fwupd_progress(void);                     /* 0..100 */
const char *fwupd_error(void);                /* English: tr() it to show */
bool fwupd_supported(void);                   /* a second slot and a key */
void fwupd_address(char *out, int cap);       /* "" if none */
bool fwupd_set_address(const char *url);      /* "" goes back to the built-in one */
bool fwupd_auto(void);
void fwupd_set_auto(bool on);

void fwupd_tick(void);
bool fwupd_handle(const evt_t *e);
int32_t fwupd_wait_ms(void);

#endif
