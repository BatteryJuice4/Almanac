/*
 * templates.h — records made often, kept to start new ones from: Memo Pad's and Date Book's
 * New from Template... and Save as Template....
 *
 * One small file each on the card, named as the user named it:
 *   PDA/templates/memos/<name>.md     the memo's text
 *   PDA/templates/events/<name>.json  the event's fields without its date (apps/datebook)
 * In both, {date}, {time} and {day} become today's (an event's: its day's)
 * when the template is used (shortcuts_fill, os/shortcuts.h).
 */
#ifndef PDA_OS_TEMPLATES_H
#define PDA_OS_TEMPLATES_H

#include <stdbool.h>

#include "os/fs.h"

#define TPL_DIR     FS_DATA_DIR "/templates"
#define TPL_MEMOS   TPL_DIR "/memos"
#define TPL_EVENTS  TPL_DIR "/events"
#define TPL_MAX     40 /* listed from one folder */
#define TPL_NAME    32 /* a name, with its NUL */
#define TPL_BYTES   4096 /* the longest template, with its NUL */

/* Room for one template's text (TPL_BYTES, PSRAM); NULL if there is none. */
char *tpl_text(void);

/* The dialogs: choose one of the folder's templates (or delete some): its text goes to `buf`
 * (TPL_BYTES). False: none chosen, or it could not be read (the user was told). `help` is
 * what to say when there is none. */
bool tpl_choose(const char *dir, const char *ext, const char *help, char *buf);
/* Asks for a name (`suggest`: the record's title) and writes the template. `priv`: the record
 * is private, which a template is not: asks first. True if it was saved. */
bool tpl_save(const char *dir, const char *ext, const char *suggest, bool priv, const char *text);

#endif
