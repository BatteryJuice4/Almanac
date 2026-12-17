/*
 * fprint.h — the fingerprint reader (docs/fingerprint.md): an R503-type module on the
 * expansion UART that stores and matches prints itself, so prints never leave it. This
 * service powers it when needed (exp_keep_on), checks it answers, scans for a finger
 * (one attempt per touch), enrols prints into slots 0..FPRINT_SLOTS-1 and deletes them.
 *
 * A finger is only ever a second way in: the password always works, the device lock and
 * private records never depend on the reader (os/priv.c, os/lock.c). After FPRINT_TRIES
 * wrong fingers, fingers are refused until the password is entered (fprint_password_ok).
 *
 * Only the reader the user added the fingers to is trusted: adding the first finger writes
 * a random secret into the reader's notepad (its hash is the setting "fp.pair"), checked
 * when the reader starts and again before each match counts. Somebody else's reader, with
 * their own finger in it, unlocks nothing. What this cannot stop: docs/fingerprint.md.
 *
 * News comes as EVT_EXP events with these ids (ctl.value as noted), for the app or a
 * dialog's hook; they are never used up by the OS.
 */
#ifndef PDA_OS_FPRINT_H
#define PDA_OS_FPRINT_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"

#define FPRINT_SLOTS     10 /* fingers the PDA uses (the module holds more) */
#define FPRINT_TRIES     5  /* wrong fingers before only the password works */
#define FPRINT_NAME_MAX  24
#define FPRINT_PAD_PAGE  15 /* the notepad page with the secret (0..15) */
#define FPRINT_ANSWER_MS 1500 /* a command not answered by then is sent again, then given up */

enum {
    FPRINT_EV_CHANGED = 130, /* ready or not, the slots in use, lockout: ask again */
    FPRINT_EV_MATCH,         /* a known finger: ctl.value = its slot */
    FPRINT_EV_NOMATCH,       /* a finger, not a known one (counts towards FPRINT_TRIES) */
    FPRINT_EV_ENROLL,        /* ctl.value = FPRINT_STEP_* */
};

typedef enum {
    FPRINT_STEP_PLACE = 1, /* put the finger on the reader */
    FPRINT_STEP_LIFT,      /* got it: lift the finger */
    FPRINT_STEP_AGAIN,     /* the same finger again */
    FPRINT_STEP_RETRY,     /* that picture was not clear: the same step again */
    FPRINT_STEP_DONE,      /* stored */
    FPRINT_STEP_FAILED,    /* the two pictures did not match, or the module failed */
} fprint_step_t;

bool fprint_present(void); /* a fingerprint reader is plugged in */
bool fprint_ready(void);   /* and powered and answering */
/* Slots holding a print (bit n = slot n), as last read from the module (kept in the
 * settings, so known while the module is off). */
uint16_t fprint_slots(void);
int fprint_count(void);
/* A finger may be offered: a reader is in, it holds prints, and the tries are not used up. */
bool fprint_usable(void);
bool fprint_locked_out(void);
/* The reader that is in is not the one this device added its fingers to. */
bool fprint_other(void);
/* Forgets every finger (they stay in their reader, which is no longer trusted), so that
 * fingers can be added to another reader. Ask the user first. */
void fprint_forget(void);
/* The password was entered: fingers are allowed again. */
void fprint_password_ok(void);

/* Encrypted private records (os/seal.h): a key made from the paired reader's secret, known
 * from the last finger that matched since the device started. take: copies it (false if
 * none); wrap: gives the key in memory a copy for it (seal_finger_paired). */
bool fprint_take_key(uint8_t out[32]);
void fprint_wrap_key(void);

/* Each finger's name ("fp.name.N" in the settings). */
const char *fprint_name(int slot);
void fprint_set_name(int slot, const char *name);
int fprint_free_slot(void); /* -1 if all FPRINT_SLOTS are used */

/* Scanning: powers the reader (if needed) and reports each touch, until stopped. */
void fprint_scan(bool on);
/* Enrols a finger into slot (two touches); FPRINT_EV_ENROLL reports each step. */
bool fprint_enroll(int slot);
void fprint_cancel(void); /* stops enrolling (nothing is stored) */
bool fprint_enrolling(void);
bool fprint_delete(int slot);

bool fprint_handle(const evt_t *e); /* from os_sys_handle: the module's traffic */
void fprint_tick(void);             /* answers that never came */
int32_t fprint_wait_ms(void);       /* until fprint_tick() has something to do, or -1 */

#endif
