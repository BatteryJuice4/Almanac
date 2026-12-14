/*
 * notify.h — the notification list: what happened while you were not looking (missed
 * alarms, texts, mail, mesh messages, weather alerts, and card apps' own). Newest first,
 * at most NOTIFY_MAX; kept in /flash/notify.json so it survives turning off (waking from
 * deep sleep restarts the firmware). The silkscreen shows a mark while some are unseen;
 * tapping it opens the list (apps/notify).
 *
 * Whether opening an app clears its notifications: a system-wide choice (on by default),
 * and, when that is off, each app's own (off by default). Kept in NOTIFY_SET_FILE.
 */
#ifndef PDA_OS_NOTIFY_H
#define PDA_OS_NOTIFY_H

#include <stdbool.h>
#include <stdint.h>

#define NOTIFY_MAX      32
#define NOTIFY_FILE     "/flash/notify.json"
#define NOTIFY_SET_FILE "/flash/notifyset.json"
#define NOTIFY_SET_APPS 64 /* apps that clear theirs while the system-wide choice is off */
#define NOTIFY_APP      24 /* bytes: an app's name (os_app_t.name, or a card app's folder) */
#define NOTIFY_TITLE    40
#define NOTIFY_TEXT     100

typedef struct {
    int64_t when; /* RTC seconds (UTC) */
    char app[NOTIFY_APP];
    char title[NOTIFY_TITLE];
    char text[NOTIFY_TEXT];
    bool seen;
} notify_t;

void notify_init(void); /* reads the file (at start) */
/* Adds one at the top (the oldest goes when full). app: who opens it (may be ""). */
void notify_post(const char *app, const char *title, const char *text);
int notify_count(void);
int notify_unseen(void);
const notify_t *notify_get(int i); /* 0 = newest */
void notify_remove(int i);
void notify_clear(void);
void notify_clear_app(const char *app); /* the app was opened: its news is no longer news */
void notify_seen(void);                 /* the list was looked at */

/* ---- Clearing when an app opens ---- */
bool notify_clear_on_open(void); /* system-wide: every app clears its notifications */
void notify_set_clear_on_open(bool on);
void notify_set_reset(void); /* these choices as they came: no app clears */
bool notify_app_clears(const char *app); /* the app's own choice (counts when the above is off) */
void notify_set_app_clears(const char *app, bool on);
bool notify_clears(const char *app); /* what happens: system-wide on, or the app's choice */

#endif
