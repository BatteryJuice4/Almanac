/*
 * xfer.h — File Transfer's parts (apps/transfer): the screens (transfer.c), the saved sites
 * (xfer_sites.c) and the SFTP session (xfer_sftp.c).
 */
#ifndef PDA_APPS_TRANSFER_XFER_H
#define PDA_APPS_TRANSFER_XFER_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "os/evt.h"

#define XF_PATH_MAX 256 /* a path on the computer */

/* ---- xfer_sites.c: /flash/transfer.json ---- */
#define XF_SITES_MAX 16
#define XF_SITES_FILE "/flash/transfer.json" /* no passwords; in os/backup.c's list */
typedef struct {
    char name[24];
    char host[HAL_NET_HOST_MAX];
    uint16_t port;
    char user[32];
    char key[24];     /* an SSH key's name in /flash/ssh/keys, "" = a password */
    char folder[96];  /* where to start, "" = the user's home */
} xf_site_t;

void xsites_load(xf_site_t *sites, int *count);
int xsites_save(const xf_site_t *sites, int count);
/* The SSH keys imported (Terminal > SSH Keys): their names, without the ".pub" halves. */
int xsites_keys(char names[][24], int max);

/* ---- xfer_sftp.c: one SFTP session ---- */
enum { XS_OFF, XS_CONNECTING, XS_LOGIN, XS_READY };
/* Questions the session waits on (asked by transfer.c, answered with xs_answer). */
enum { XQ_NONE, XQ_TRUST, XQ_CHANGED, XQ_USER, XQ_PASS, XQ_PHRASE };
/* Jobs, one at a time. */
enum { XJ_NONE, XJ_HOME, XJ_LIST, XJ_GET, XJ_PUT, XJ_MKDIR, XJ_RMDIR, XJ_UNLINK, XJ_RENAME };

typedef struct {
    char name[HAL_FS_NAME_MAX];
    uint64_t size;
    uint32_t mtime;
    bool dir;
} xf_ent_t;

bool xs_available(void); /* SSH is in this build */
bool xs_start(void);     /* app start: memory from the app heap; false: none */
/* Connects (Wi-Fi must be up). false with why: no Wi-Fi, a bad host... */
bool xs_connect(const xf_site_t *site, char *why, int cap);
void xs_close(void);
int xs_state(void);
void xs_event(const evt_t *e); /* EVT_NET */
void xs_tick(void);            /* EVT_NIL: keepalives, and work left over */

/* The question waiting (XQ_*), its words in text. */
int xs_question(const char **text);
/* The answer (a password, "yes"), or NULL to give up (the session ends). */
void xs_answer(const char *answer);

/* Starts a job: XJ_HOME (where the session starts: `a` is the site's folder or "");
 * XJ_LIST a folder `a` into ents (max); XJ_GET `a` (remote) to `b` (local); XJ_PUT `b`
 * (local) to `a` (remote); XJ_MKDIR, XJ_RMDIR, XJ_UNLINK `a`; XJ_RENAME `a` to `b`.
 * false if busy or not ready. */
bool xs_job(int kind, const char *a, const char *b, xf_ent_t *ents, int max);
bool xs_busy(void);
/* A job that ended since the last call: its kind, with rc (0 or a libssh2/SFTP failure) and
 * the words for a failure in msg; XJ_NONE if none. For XJ_HOME the folder is in msg; for
 * XJ_LIST the count of entries in *count. */
int xs_take_done(int *rc, char *msg, int cap, int *count);
/* A transfer's bytes so far and in all (total 0: not known). */
void xs_progress(uint64_t *done, uint64_t *total);
/* Why the session ended (after it went XS_OFF by itself), or "". */
const char *xs_ended(void);

/* SFTP's "no such file" (for a folder that is already there and the like). */
bool xs_rc_is_missing(int rc);
bool xs_rc_is_exists(int rc);

#endif
