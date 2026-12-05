/*
 * mail_store.h — Mail's folders on the card (docs/mail.md "Files on the card"):
 *
 *   PDA/mail/<account>/<Box>/<n>.eml   one message per file (RFC 5322)
 *   PDA/mail/<account>/Inbox/state.json
 *   PDA/.index/mail-<account>-<box>.idx   the folder's list (a cache)
 *
 * Inbox files are named by the server's IMAP UID; the other boxes number their files
 * 1, 2, 3... A folder list comes from the index where a file's name, size and time still
 * match, and from the file's header otherwise (the index is then saved again), so files
 * a PC adds, changes or removes are noticed.
 */
#ifndef PDA_OS_MAIL_STORE_H
#define PDA_OS_MAIL_STORE_H

#include <stdbool.h>
#include <stdint.h>

#include "os/fs.h"

#define MAIL_DIR         FS_CARD_DIR "/mail"
#define MAIL_ACCT_ID_MAX 17 /* including the NUL */

enum { MBOX_INBOX, MBOX_OUTBOX, MBOX_DRAFTS, MBOX_SENT, MBOX_TRASH, MBOX_COUNT };

/* "Inbox", "Outbox", ... (the folder names on the card, and what the app shows). */
const char *mstore_box_name(int box);

/* PDA/mail/<acct>/<Box>[/<file>]. Returns 0, or HAL_FS_EINVAL if it doesn't fit. */
int mstore_path(const char *acct, int box, const char *file, char *out, int cap);

/* A valid account folder name: 1..16 of a-z, 0-9, '-'. */
bool mstore_acct_id_ok(const char *id);

/* ---- Listing ---- */

enum {
    MSTORE_UNSEEN = 1 << 0,  /* Inbox: not read yet */
    MSTORE_PARTIAL = 1 << 1, /* only the start was downloaded (X-Almanac-Partial) */
    MSTORE_MIXED = 1 << 2,   /* multipart/mixed: probably has attachments */
};

typedef struct {
    char file[20]; /* "1234.eml" */
    uint32_t num;  /* the number in the name (the UID in Inbox) */
    uint32_t size, mtime;
    int64_t date; /* UTC from the Date field; the file time when it has none */
    uint8_t flags;
    char from[44]; /* display name or address, UTF-8 (cut on a character) */
    char to[44];   /* first recipient (Outbox, Drafts, Sent show it) */
    char subject[80];
} mstore_msg_t;

/*
 * Lists a box, newest first. `scratch` (>= 4 KB) holds each header read. Returns the
 * number of messages (at most cap; the newest are kept), or a HAL_FS_E* error. A box
 * that does not exist yet is empty. In Inbox, flags get MSTORE_UNSEEN from the state's
 * unseen list when `st` is given.
 */
struct mstore_state;
int mstore_list(const char *acct, int box, const struct mstore_state *st, mstore_msg_t *out,
                int cap, char *scratch, int scratch_cap);

/* Reads a message (or its first cap - 1 bytes) into buf, NUL-terminated. Returns the
 * bytes read or an error. */
int mstore_read(const char *acct, int box, const char *file, char *buf, int cap);

/* The next free local number in a box (1 + the highest file number there). */
uint32_t mstore_next_num(const char *acct, int box);

/* Opens a writer for a new file "<num>.eml" in a box (created if needed); the file
 * appears on fs_writer_commit. */
int mstore_create(const char *acct, int box, uint32_t num, fs_writer_t *w);

/* Moves a message to another box under its next free number (file name in newfile, may
 * be NULL). 0 or an error. */
int mstore_move(const char *acct, int from_box, const char *file, int to_box, char *newfile,
                int nf_cap);

int mstore_remove(const char *acct, int box, const char *file);

/* Removes Trash files older than `before` (file time, the same clock hal_fs uses).
 * Returns how many went. */
int mstore_empty_trash(const char *acct, uint32_t before);

/* Removes the whole account folder and its indexes (account deleted). */
int mstore_remove_account(const char *acct);

/* ---- Inbox state (state.json) ---- */

#define MSTORE_UNSEEN_MAX  1024
#define MSTORE_PENDING_MAX 128

enum { MSTORE_OP_SEEN = 1, MSTORE_OP_UNSEEN, MSTORE_OP_DELETE };

typedef struct {
    uint32_t uid;
    uint8_t op;
} mstore_op_t;

typedef struct mstore_state {
    uint32_t uidvalidity; /* 0 until the first check */
    int n_unseen;
    uint32_t unseen[MSTORE_UNSEEN_MAX]; /* sorted */
    int n_pending;
    mstore_op_t pending[MSTORE_PENDING_MAX]; /* in the order made */
} mstore_state_t;

/* A missing or unreadable file gives an empty state (0, or the error it met). `text`
 * holds the file while it is read: MSTORE_STATE_TEXT_MAX bytes always suffice. */
#define MSTORE_STATE_TEXT_MAX (MSTORE_UNSEEN_MAX * 11 + MSTORE_PENDING_MAX * 36 + 256)
int mstore_state_load(const char *acct, mstore_state_t *st, char *text, int cap);
int mstore_state_save(const char *acct, const mstore_state_t *st);

bool mstore_is_unseen(const mstore_state_t *st, uint32_t uid);
/* Changes the local unseen mark only (what the server said). */
void mstore_set_unseen(mstore_state_t *st, uint32_t uid, bool unseen);
/* A change made on the device: sets the mark and queues it for the server. A change that
 * undoes a queued one replaces it; a delete drops the uid's other queued changes. False
 * if the queue is full. */
bool mstore_change(mstore_state_t *st, uint32_t uid, int op);
/* Drops the uid's queued change (the server has it). */
void mstore_op_done(mstore_state_t *st, uint32_t uid);

#endif /* PDA_OS_MAIL_STORE_H */
