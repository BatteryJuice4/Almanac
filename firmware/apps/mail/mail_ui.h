/*
 * mail_ui.h — what the Mail app's two files share (apps/mail/mailapp.c: list and message;
 * apps/mail/mail_forms.c: writing, accounts, preferences).
 */
#ifndef PDA_APP_MAIL_UI_H
#define PDA_APP_MAIL_UI_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/mail.h"
#include "ui/form.h"

#define MUI_TITLE "Mail"

/* The account and folder shown in the list. */
extern int mui_acct;
extern int mui_box;

/* Shows a form (it becomes the one events go to) and draws it. */
void mui_show(ui_form_t *f);
/* The form events go to now. */
ui_form_t *mui_current_form(void);
/* Back to the message list, reloaded; `select` a file name to keep in view, or NULL. */
void mui_show_list(const char *select);
/* Writes UTF-8 text as shown: characters no font draws (emoji) as "?", tabs as spaces. */
void mui_fold(const char *in, char *out, int cap);
/* A short status line for the list ("Checked 10:42", the last error, the progress). */
void mui_status_text(char *out, int cap);

/* ---- Writing (mail_forms.c) ---- */

enum { MW_NEW, MW_REPLY, MW_REPLY_ALL, MW_FORWARD, MW_EDIT };

/* Allocates the write screen's buffers from the app heap. False: no memory. */
bool mwrite_init(void);
/* Opens the write screen. For a reply or forward `msg` (len bytes) is the message
 * answered; for MW_EDIT a draft or an unsent message (from `box`/`file`, removed once the
 * new one is saved). */
void mwrite_open(int mode, const char *msg, int len, int box, const char *file);
/* A new message to `to` (Address Book, Find...). */
void mwrite_open_to(const char *to);
/* A new message with these filled in (any may be ""): a mailto: link, or text sent to Mail. */
void mwrite_open_with(const char *to, const char *subject, const char *text);
/* Handles an event for the write, details, accounts and preferences screens. True if the
 * form shown is one of them (the event was theirs). */
bool mforms_handle(const evt_t *e);
bool mforms_showing(void);
/* Saves what is being written as a draft (the app is stopping). */
void mwrite_stop(void);

/* Accounts and preferences screens. */
void maccts_open(void);
void mprefs_open(void);
bool mprefs_dialog(void); /* Settings > App Settings */

#endif
