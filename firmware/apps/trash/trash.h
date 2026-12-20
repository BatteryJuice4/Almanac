/*
 * trash.h — deleted records are kept for 30 days in the card's PDA/trash/, where the Trash
 * app (trash_app.c) puts them back or deletes them for good (docs/decisions.md 2026-12-13).
 *
 * One file each, in the record's own format, named for when it was deleted (UTC) and what
 * it is, "private-" before that when the record is marked private (os/priv.h), so the list
 * never has to open a file to know it:
 *   20261213T101500-memo-0003.md          the memo's, sketch's, photo's or recording's own
 *   20261213T101501-photo-IMG_0001.jpg    file, moved here under its name
 *   20261213T101502-private-contact.vcf   one vCard
 *   20261213T101503-event.ics             one event with its series' moved dates
 *   20261213T101504-todo.jsonl            to-dos, one JSON object a line (todo_db.h): more
 *                                         than one after Delete Completed
 *   20261220T101505-texts.jsonl           texts, lines of the texts' log (apps/messages/msg_log.h):
 *                                         a conversation, or one text
 * Files whose names say something else are left alone.
 */
#ifndef PDA_APPS_TRASH_H
#define PDA_APPS_TRASH_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "os/fs.h"
#include "os/os.h"

#define TRASH_DIR  "/sd/PDA/trash"
#define TRASH_DAYS 30

typedef enum {
    TRASH_MEMO,
    TRASH_TODO,
    TRASH_CONTACT,
    TRASH_EVENT,
    TRASH_SKETCH,
    TRASH_PHOTO,
    TRASH_VOICE,
    TRASH_TEXTS,
    TRASH_KINDS
} trash_kind_t;

typedef struct {
    char name[HAL_FS_NAME_MAX]; /* in TRASH_DIR */
    int64_t when;               /* deleted at (UTC) */
    uint32_t size;
    uint8_t kind;
    bool priv;
} trash_item_t;

/* ---- Deleting: call before the record leaves its app's list. False if it could not be
 * kept; then trash_gone_for_good() asks whether to delete it all the same. ---- */

/* Moves a memo's, sketch's, photo's or recording's file here (so it is gone from `path`). */
bool trash_file(trash_kind_t kind, const char *path, bool priv);
bool trash_memo(int i);      /* memo i of memo_db */
bool trash_sketch(int i);    /* sketch i of sketch_db */
bool trash_todo(int i);     /* item i of todo_db */
bool trash_todos_done(void); /* every finished item, as one */
bool trash_contact(int rec); /* record rec of addr_db */
bool trash_event(int i);     /* event i of dbk_db: the whole series */
/* A record file written by the app itself (texts: msg_log.c): begin, put lines into w, end. */
bool trash_begin(trash_kind_t kind, bool priv, fs_writer_t *w);
bool trash_end(fs_writer_t *w, bool ok);
const char *trash_last_path(void); /* the record file written last */

/* "It can't be kept in Trash...": true = delete it anyway. */
bool trash_gone_for_good(void);

/* ---- Undo (ui/toast.h, 2026-12-17): an app offers "Undo" after a delete. trash_undo_begin()
 * before it; what goes into the trash from then on (up to TRASH_UNDO_MAX files) is the step.
 * trash_undo() takes it out again: a moved file goes back where it was; a record's file is
 * deleted, as the app puts the record back itself from the copy it kept. False if something
 * could not be put back (then it stays in the trash) or the step was too big to keep. ---- */
#define TRASH_UNDO_MAX 16
void trash_undo_begin(void);
bool trash_undo(void);

/* ---- The list ---- */

/* Reads the folder into out (newest first; at most cap) and deletes what has been there for
 * TRASH_DAYS. Returns how many. With out NULL it only does the second. */
int trash_scan(trash_item_t *out, int cap);
/* Understands a file name (when, kind, priv). False if it is not one of ours. */
bool trash_parse_name(const char *name, trash_item_t *out);

const char *trash_kind_name(int kind); /* "Memo" */
/* What to call it, read from the file: a memo's first line, a contact's name... */
void trash_title(const trash_item_t *it, char *out, int cap);

/* Puts it back into its app (with its own ID, so a sync knows it again) and takes it out of
 * the trash. Needs the app heap. 0 or HAL_FS_E*: then it is still in the trash. */
int trash_put_back(const trash_item_t *it);
int trash_delete(const trash_item_t *it);

extern const os_app_t trash_app;

#endif
