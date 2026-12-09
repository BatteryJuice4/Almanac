/*
 * notify.h — the notification list: what happened while you were not looking (missed
 * alarms, texts, mail, mesh messages, weather alerts, and card apps' own). Newest first,
 * at most NOTIFY_MAX; kept in /flash/notify.json so it survives turning off (waking from
 * deep sleep restarts the firmware). The silkscreen shows a mark while some are unseen;
 * tapping it opens the list (apps/notify).
 */
#ifndef PDA_OS_NOTIFY_H
#define PDA_OS_NOTIFY_H

#include <stdbool.h>
#include <stdint.h>

#define NOTIFY_MAX   32
#define NOTIFY_FILE  "/flash/notify.json"
#define NOTIFY_APP   24 /* bytes: an app's name (os_app_t.name, or a card app's folder) */
#define NOTIFY_TITLE 40
#define NOTIFY_TEXT  100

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

#endif
