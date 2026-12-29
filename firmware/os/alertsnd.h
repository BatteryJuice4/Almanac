/*
 * alertsnd.h — alert sounds by name (docs/alert-sounds.md, 2026-12-28): which sound a
 * notification, a text or a call plays, and what that sound is.
 *
 * A sound is named by a short text, its "spec" (kept in files and settings, never shown):
 *   ""           the default for where it is set (the next choice down the line below)
 *   "system"     the system's sound for the kind (Settings ▸ Sounds ▸ Tones...)
 *   "none"       nothing: no sound and no vibration (2026-12-29; it vibrated before)
 *   "vibrate"    vibration only, also with Settings ▸ Sounds at Sound (2026-12-29)
 *   "chime" ...  one of the built-in sounds (alertsnd_builtin); "standard" is the old pair
 *   "app:NAME"   a sound the app lists in its manifest (pda.h revision 71), or a built-in
 *                app's own
 *   "file:NAME"  NAME.wav in ALERTSND_DIR on the card: the user's own recording
 * A sound is a tune (os/tune.h), which plays on a buzzer or the speaker, or a recording,
 * which plays on the speaker or headphones (os/alertwav.h) with a tune standing in for it
 * where it can't (a buzzer, the speaker busy, no memory).
 *
 * What a notification plays: the sound the user chose for the app (Notifications ▸ Sounds),
 * else the one the app asked for (pda_notify_sound), else the app's own default (its
 * manifest's "notify_sound", or the built-in table), else the system's message sound. A
 * text: the contact's text tone first. A call: the contact's ringtone, else the system's.
 * An alarm: the Date Book event's own sound, else Date Book's, else the system's; the
 * Clock's alarm, the Clock's sound, else the system's.
 *
 * Do Not Disturb (os/sounds.h) asks each app's choice here: ALERTSND_DND_FILE holds the
 * apps the user set, {"clock": "vibrate", "weather": "sound"}; an app not there is silent,
 * the Clock vibrates (user, 2026-12-29).
 */
#ifndef PDA_OS_ALERTSND_H
#define PDA_OS_ALERTSND_H

#include <stdbool.h>

#include "hal.h"
#include "os/fs.h"

#define ALERTSND_SPEC      48 /* bytes of a spec, with its end */
#define ALERTSND_TITLE     40 /* bytes of a name shown */
#define ALERTSND_DIR       FS_CARD_DIR "/sounds"
#define ALERTSND_APPS_FILE "/flash/appsounds.json" /* {"mail": "chime", ...} */
#define ALERTSND_APPS_MAX  64                      /* apps with a sound of the user's */
#define ALERTSND_LIST_MAX  48                      /* an app's sounds, or the user's files */
#define ALERTSND_DND_FILE  "/flash/dnd.json"       /* each app's Do Not Disturb choice */
#define ALERTSND_DND_MAX   128                     /* apps in it */

enum {
    ALERTSND_MESSAGE = 0,
    ALERTSND_RING = 1,
    ALERTSND_ALARM = 2, /* rings until a tap, about 85 s (SND_ALARM_MS) */
};

/* What plays: a tune, a recording, or neither (silent). */
typedef struct {
    hal_tone_t t[HAL_TONES_MAX];
    int n;     /* tones in t; 0 with silent */
    int times; /* rounds of t: 1, or enough for a ring */
    bool silent;
    bool vibrate; /* with silent: the standard pattern's vibration ("vibrate") */
    char wav[HAL_FS_PATH_MAX]; /* a recording to play instead on the speaker, or "" */
} alertsnd_t;

/* ---- The built-in sounds ---- */
int alertsnd_builtins(void);
/* The i-th: its spec, and its English name (tr() it to show) and whether it is a ringtone. */
const char *alertsnd_builtin(int i, const char **title, bool *ring);

/* Turns a spec into what plays. app: whose "app:" names these are ("" for none). kind:
 * ALERTSND_* for "", "system" and "standard". A spec that is not there (an app removed, a
 * file deleted) plays the system's sound; false only with nothing at all to play. */
bool alertsnd_load(const char *app, const char *spec, int kind, alertsnd_t *out);
/* Its name for showing (translated): "Chime", "Bell", "My song", "None". */
void alertsnd_title(const char *app, const char *spec, int kind, char *out, int cap);

/* ---- System-wide choices (cfg "sound.message", "sound.ring", "sound.alarm";
 * "" = "standard") ---- */
void alertsnd_system(int kind, char *out, int cap);
void alertsnd_set_system(int kind, const char *spec);

/* ---- Apps ---- */
/* The app's own default: "app:NAME" from its manifest, a built-in app's, or "system". */
void alertsnd_app_default(const char *app, char *out, int cap);
/* The user's choice for the app; false: none (the app's default plays). */
bool alertsnd_app_override(const char *app, char *out, int cap);
/* Sets it; "" removes it (back to the app's own default). */
void alertsnd_set_app_override(const char *app, const char *spec);
void alertsnd_reset_apps(void); /* every app back to its own (Settings' reset) */
/* What a notification of the app plays: asked is the app's own wish (a name of its sounds,
 * "none", or NULL / "" for its default). */
void alertsnd_for_app(const char *app, const char *asked, char *out, int cap);
/* The sounds the app lists (specs "app:NAME"), up to cap; their count. */
int alertsnd_app_list(const char *app, char (*specs)[ALERTSND_SPEC], int cap);

/* ---- Do Not Disturb: what each app may do while it is on ---- */
enum { ALERTSND_DND_SILENT = 0, ALERTSND_DND_VIBRATE = 1, ALERTSND_DND_SOUND = 2 };
int alertsnd_dnd(const char *app); /* "" (the system's own alerts): silent */
void alertsnd_set_dnd(const char *app, int choice);
void alertsnd_reset_dnd(void); /* every app back to its first choice */

/* ---- The user's recordings: ALERTSND_DIR's WAV files (specs "file:NAME") ---- */
int alertsnd_files(char (*specs)[ALERTSND_SPEC], int cap);

/* ---- Contacts (X-ALMANAC-RINGTONE, X-ALMANAC-TEXTTONE in contacts.vcf) ---- */
/* Address Book's lookup: a number's ringtone and text tone specs ("" each if none). */
typedef bool (*alertsnd_contact_fn)(const char *number, char *ring, char *text, int cap);
void alertsnd_set_contacts(alertsnd_contact_fn fn);
/* The contact's spec for a kind; "" when the number is no contact's or it has none. */
void alertsnd_contact(const char *number, int kind, char *out, int cap);

/* ---- Choosing (os/alertsnd_pick.c) ---- */
enum {
    ALERTSND_PICK_OWN = 1,     /* first "App's own (Ping)": spec "" (no choice of the user's) */
    ALERTSND_PICK_DEFAULT = 2, /* first "Default": spec "" (a contact: the system's) */
    ALERTSND_PICK_SYSTEM = 4,  /* "System sound": spec "system" */
    ALERTSND_PICK_APPS = 8,    /* the app's own sounds (app:) */
};
/* A list of sounds, each played as it is marked. spec (cap bytes) is marked first and set
 * on OK. title: English. True for OK. */
bool alertsnd_pick(const char *title, const char *app, int kind, int flags, char *spec, int cap);

#endif /* PDA_OS_ALERTSND_H */
