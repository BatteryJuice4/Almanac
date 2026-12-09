/*
 * mail.h — the Mail service (docs/mail.md "The service"): sends each account's Outbox over
 * SMTP and copies its INBOX over IMAP, one account and one connection at a time, in the
 * background of whatever app is open. It runs on EVT_NET events (hal_net_*), so nothing
 * blocks. The app asks for checks and shows the progress; when new mail arrives while
 * another app is open, the service shows an alert.
 *
 * The service tells the Mail app (mail_set_app) with EVT_MAIL, ctl.id = MAIL_EV_*:
 *   MAIL_EV_PROGRESS  the status changed (mail_status()); value 1 if a message was saved
 *   MAIL_EV_DONE      every account is done; value = new unread messages in this check
 */
#ifndef PDA_OS_MAIL_H
#define PDA_OS_MAIL_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/mail_acct.h"
#include "os/os.h"

enum { MAIL_EV_PROGRESS = 1, MAIL_EV_DONE };

enum {
    MAIL_IDLE,
    MAIL_CONNECTING,
    MAIL_SENDING,
    MAIL_CHECKING,
};

typedef struct {
    int state;       /* MAIL_* */
    int acct;        /* the account being worked on, or -1 */
    int done, total; /* messages sent / fetched of this step */
    char text[64];   /* "Getting 3 of 12..." for the app's status line */
} mail_status_t;

#define MAIL_FETCH_MAX 100 /* new messages fetched per check and account */

void mail_init(void);
void mail_set_app(const os_app_t *app);

/* Starts sending and checking every account (acct = -1) or one. send_only: just the
 * Outbox. Ignored while a check runs (it is already doing it) or with no Wi-Fi (the status
 * says so). Returns false if nothing was started. */
bool mail_check(int acct, bool send_only);
/* Timed checks' interval in minutes: 0 when off or without accounts (os/bgwake.c). */
int mail_auto_minutes(void);
/* Stops the current check (keeps everything fetched so far). */
void mail_cancel(void);
bool mail_busy(void);

void mail_status(mail_status_t *out);
/* The last finished check of an account: its time (UTC, 0 = never) and result ("" if it
 * went well, otherwise what went wrong in words). */
int64_t mail_last_check(int acct);
const char *mail_last_error(int acct);

/* The account's Inbox state (unseen marks and queued changes), for the app: read with
 * mail_state(), changed with the helpers, which save it. NULL with no card. */
const mstore_state_t *mail_state(int acct);
/* Marks a message read / unread, or deletes it (moved to the local Trash), and queues the
 * change for the server. 0 or an error. */
int mail_mark_seen(int acct, uint32_t uid, bool seen);
int mail_delete(int acct, int box, const char *file);

/* Messages that failed to send are kept in Outbox with "<n>.err" beside them holding the
 * server's answer. Copies it into out ("" if none). */
void mail_send_error(int acct, const char *file, char *out, int cap);

/* For the OS loop (os.c): the EVT_NET and EVT_MAIL events, timeouts and timed checks. */
bool mail_handle(const evt_t *e);
void mail_tick(void);
int32_t mail_wait_ms(void); /* until mail_tick() has work: -1 for none */

/* Words for a hal_net error (status lines, account tests). */
const char *mail_net_error_text(int err);

#endif /* PDA_OS_MAIL_H */
