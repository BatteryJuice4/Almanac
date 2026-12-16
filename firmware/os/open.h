/*
 * open.h — handing a link, a file or some text to the app that takes it (pda.h revision 45).
 *
 * open_thing(): a link ("https://...", "mailto:ann@x.org", "gemini://...": its scheme) or a
 * file on the card (a full /sd path: its extension) goes to the app that opens such things.
 * Built-in apps say so in os_app_t (`opens`: "mailto:\nsms:"; files through open_file), card
 * apps in the manifest ("opens": ["https:", ".ipuz"]). One app: it opens; several: the user
 * chooses (Open With); none: OPEN_NONE.
 *
 * open_share(): text goes to an app the user chooses (Send To): the built-in apps with a
 * `receive` hook (Memo Pad, To Do, Mail) and card apps whose manifest says "receives":
 * ["text"].
 *
 * The app chosen starts with the thing waiting: built-in apps take it in their start
 * (open_take), card apps through pda_launch_reason() and pda_launch_text().
 */
#ifndef PDA_OS_OPEN_H
#define PDA_OS_OPEN_H

#include <stdbool.h>

#include "os/os.h"
#include "pda.h"

#define OPEN_CHOICES 12 /* apps offered in one Open With or Send To */

typedef enum { OPEN_URL = 1, OPEN_FILE = 2, OPEN_TEXT = 3 } open_kind_t;

/* 1 when an app was chosen (it starts once the current one stops), 0 when the user
 * cancelled, PDA_E_NOENT when no app takes it, PDA_E_INVAL for an empty or too long thing. */
int open_thing(const char *what);
int open_share(const char *text);

/* In a built-in app's start: the thing handed to it, if it is the one chosen (else NULL).
 * Taking it clears it. */
const char *open_take(const os_app_t *app, open_kind_t *kind);

/* The card app now running: why it started (PDA_LAUNCH_OPEN / _SHARE, else -1) and what. */
int open_launch_kind(void);
int open_launch_text(char *out, int cap);
/* True if the card app now running was opened with this very file (a full /sd path): it may
 * read it (pda_file_read, _read_at, _size), never write it. */
bool open_launch_file(const char *path);

void open_app_stopped(const os_app_t *app); /* what it was handed is gone with it */

/* A link's parts, percent-decoded: what follows "scheme:" up to '?' ("mailto:ann@x.org?..."
 * gives "ann@x.org"), and the value of `key` in what follows '?' ("" when missing). */
void open_url_target(const char *url, char *out, int cap);
void open_url_param(const char *url, const char *key, char *out, int cap);

#endif /* PDA_OS_OPEN_H */
