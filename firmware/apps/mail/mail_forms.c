/*
 * mail_forms.c — Mail's write screen (with Details and an Address Book lookup), the
 * accounts list and editor, and the preferences (docs/mail.md "The app").
 *
 * Writing: To, Cc and Subj fields over the text. Send saves the message in the account's
 * Outbox and, with Wi-Fi on, starts sending at once. Cancel offers to keep it in Drafts;
 * a message being written when the app stops is kept in Drafts without asking. Replies
 * quote the message ("> "), forwards copy it under a "Forwarded message" line; the
 * account's signature goes under new text. Text is UTF-8; characters no font draws
 * (emoji) show as '?' (mui_fold).
 *
 * Accounts: New asks for the provider first (its servers and ports are filled in), then
 * the rest. The port picks the security: 993 and 465 are TLS from the start, any other
 * port uses STARTTLS; mail is never sent without encryption from here.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/mail/mail_ui.h"
#include "hal.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/mail.h"
#include "os/mail_acct.h"
#include "os/mime.h"
#include "os/os.h"
#include "os/tz.h"

#define TEXT_MAX   8192
#define QUOTE_MAX  (32 * 1024)
#define LOOKUP_MAX 300

/* ---- Write form ------------------------------------------------------------------------ */

enum {
    ID_W_TO = 1,
    ID_W_CC,
    ID_W_SUBJ,
    ID_W_TEXT,
    ID_W_SCROLL,
    ID_W_SEND,
    ID_W_CANCEL,
    ID_W_DETAILS,
    ID_W_LOOKUP,
    ID_W_L1,
    ID_W_L2,
    ID_W_L3,
};

static char s_to[512], s_cc[512], s_bcc[256], s_subj[160];
static char *s_text;  /* TEXT_MAX */
static char *s_quote; /* QUOTE_MAX scratch for the message answered */
static ui_field_t s_to_f = {.buf = s_to, .cap = sizeof(s_to), .editable = true, .no_words = true};
static ui_field_t s_cc_f = {.buf = s_cc, .cap = sizeof(s_cc), .editable = true, .no_words = true};
static ui_field_t s_subj_f = {s_subj, sizeof(s_subj), 0, 0, 0, false, true, 0};
static ui_field_t s_text_f = {NULL, TEXT_MAX, 0, 0, 0, true, true, ID_W_SCROLL};
static ui_scroll_t s_text_scroll;
static char s_w_title[24];

static ui_widget_t s_write_w[] = {
    {ID_W_L1, UI_LABEL, 0, {2, 21, 34, 12}, "To:", &ui_font_bold, 0, NULL},
    {ID_W_TO, UI_FIELD, 0, {38, 20, 200, 14}, NULL, NULL, 0, &s_to_f, UI_A_WIDE},
    {ID_W_L2, UI_LABEL, 0, {2, 37, 34, 12}, "Cc:", &ui_font_bold, 0, NULL},
    {ID_W_CC, UI_FIELD, 0, {38, 36, 200, 14}, NULL, NULL, 0, &s_cc_f, UI_A_WIDE},
    {ID_W_L3, UI_LABEL, 0, {2, 53, 34, 12}, "Subj:", &ui_font_bold, 0, NULL},
    {ID_W_SUBJ, UI_FIELD, 0, {38, 52, 200, 14}, NULL, NULL, 0, &s_subj_f, UI_A_WIDE},
    {ID_W_TEXT, UI_FIELD, 0, {2, 72, 226, 144}, NULL, NULL, 0, &s_text_f, UI_A_FILL},
    {ID_W_SCROLL,
     UI_SCROLL,
     0,
     {230, 72, 10, 144},
     NULL,
     NULL,
     0,
     &s_text_scroll,
     UI_A_RIGHT | UI_A_TALL},
    {ID_W_SEND, UI_BUTTON, 0, {4, 220, 38, 18}, "Send", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_W_CANCEL, UI_BUTTON, 0, {48, 220, 46, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_W_DETAILS, UI_BUTTON, 0, {100, 220, 50, 18}, "Details", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_W_LOOKUP, UI_BUTTON, 0, {156, 220, 50, 18}, "Lookup", NULL, 0, NULL, UI_A_BOTTOM},
};

static void write_draw(ui_form_t *f)
{
    (void)f;
    ui_rect_t r = ui_anchor_rect(ui_rect(0, 68, 240, 1), UI_A_WIDE);
    ui_fb_hline(r.x, r.y, r.w, ui_role(UI_ROLE_TEXT));
}

static ui_form_t s_write_form = {
    .title = s_w_title,
    .widgets = s_write_w,
    .count = 12,
    .draw = write_draw,
};

/* ---- Details form ---------------------------------------------------------------------- */

enum { ID_D_BCC = 1, ID_D_FROM, ID_D_OK, ID_D_L1, ID_D_L2 };

static ui_field_t s_bcc_f = {
    .buf = s_bcc, .cap = sizeof(s_bcc), .editable = true, .no_words = true};
static const char *s_acct_items[MAIL_ACCT_MAX];
static ui_list_t s_from_list = {s_acct_items, 0, 0, 0, NULL};

static ui_widget_t s_details_w[] = {
    {ID_D_L1, UI_LABEL, 0, {4, 31, 40, 12}, "Bcc:", &ui_font_bold, 0, NULL},
    {ID_D_BCC, UI_FIELD, 0, {48, 30, 188, 14}, NULL, NULL, 0, &s_bcc_f, UI_A_WIDE},
    {ID_D_L2, UI_LABEL, 0, {4, 55, 40, 12}, "From:", &ui_font_bold, 0, NULL},
    {ID_D_FROM, UI_POPUP, 0, {48, 54, 150, 16}, NULL, NULL, 0, &s_from_list, UI_A_WIDE},
    {ID_D_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
};

static void details_draw(ui_form_t *f)
{
    (void)f;
    ui_text_draw(&ui_font_small, 4, 80, "Bcc addresses get the message without",
                 ui_role(UI_ROLE_TEXT));
    ui_text_draw(&ui_font_small, 4, 92, "the others seeing them.", ui_role(UI_ROLE_TEXT));
}

static ui_form_t s_details_form = {
    .title = "Message Details",
    .widgets = s_details_w,
    .count = 5,
    .draw = details_draw,
};

/* ---- Accounts list --------------------------------------------------------------------- */

enum { ID_A_LIST = 1, ID_A_DONE, ID_A_NEW, ID_A_HINT };

static ui_list_t s_acct_list = {s_acct_items, 0, -1, 0, NULL};

static ui_widget_t s_accts_w[] = {
    {ID_A_LIST, UI_LIST, 0, {4, 22, 232, 112}, NULL, NULL, 0, &s_acct_list, UI_A_WIDE},
    {ID_A_HINT,
     UI_LABEL,
     0,
     {4, 140, 232, 11},
     "Tap an account to change it.",
     &ui_font_small,
     0,
     NULL},
    {ID_A_DONE, UI_BUTTON, 0, {4, 220, 40, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_A_NEW, UI_BUTTON, 0, {50, 220, 44, 18}, "New...", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_accts_form = {
    .title = "Mail Accounts",
    .widgets = s_accts_w,
    .count = 4,
};

/* ---- Account editor -------------------------------------------------------------------- */

enum {
    ID_E_NAME = 1,
    ID_E_YOU,
    ID_E_ADDR,
    ID_E_USER,
    ID_E_PASS,
    ID_E_IMAP,
    ID_E_IMAP_PORT,
    ID_E_SMTP,
    ID_E_SMTP_PORT,
    ID_E_SIG,
    ID_E_SENT,
    ID_E_OK,
    ID_E_CANCEL,
    ID_E_DELETE,
    ID_E_LABELS, /* and up */
};

static char e_name[24], e_you[48], e_addr[96], e_user[96], e_pass[96], e_imap[65], e_smtp[65],
    e_iport[6], e_sport[6], e_sig[80], e_pass_text[16];
static ui_field_t e_name_f = {e_name, sizeof(e_name), 0, 0, 0, false, true, 0};
static ui_field_t e_you_f = {e_you, sizeof(e_you), 0, 0, 0, false, true, 0};
static ui_field_t e_addr_f = {
    .buf = e_addr, .cap = sizeof(e_addr), .editable = true, .no_words = true};
static ui_field_t e_user_f = {
    .buf = e_user, .cap = sizeof(e_user), .editable = true, .no_words = true};
static ui_field_t e_imap_f = {
    .buf = e_imap, .cap = sizeof(e_imap), .editable = true, .no_words = true};
static ui_field_t e_iport_f = {
    .buf = e_iport, .cap = sizeof(e_iport), .editable = true, .no_words = true};
static ui_field_t e_smtp_f = {
    .buf = e_smtp, .cap = sizeof(e_smtp), .editable = true, .no_words = true};
static ui_field_t e_sport_f = {
    .buf = e_sport, .cap = sizeof(e_sport), .editable = true, .no_words = true};
static ui_field_t e_sig_f = {e_sig, sizeof(e_sig), 0, 0, 0, false, true, 0};
static char e_title[24];

#define ER(i) (20 + (i) * 18)
#define EL(i, t)                                                                                   \
    {(uint16_t)(ID_E_LABELS + (i)), UI_LABEL, 0, {2, ER(i) + 1, 78, 12}, t, &ui_font_bold, 0, NULL}

static ui_widget_t s_edit_w[] = {
    EL(0, "Name:"),
    {ID_E_NAME, UI_FIELD, 0, {82, ER(0), 156, 14}, NULL, NULL, 0, &e_name_f, UI_A_WIDE},
    EL(1, "Your name:"),
    {ID_E_YOU, UI_FIELD, 0, {82, ER(1), 156, 14}, NULL, NULL, 0, &e_you_f, UI_A_WIDE},
    EL(2, "E-mail:"),
    {ID_E_ADDR, UI_FIELD, 0, {82, ER(2), 156, 14}, NULL, NULL, 0, &e_addr_f, UI_A_WIDE},
    EL(3, "User:"),
    {ID_E_USER, UI_FIELD, 0, {82, ER(3), 156, 14}, NULL, NULL, 0, &e_user_f, UI_A_WIDE},
    EL(4, "Password:"),
    {ID_E_PASS, UI_SELECTOR, 0, {82, ER(4) - 1, 100, 16}, e_pass_text, NULL, 0, NULL},
    EL(5, "IMAP:"),
    {ID_E_IMAP, UI_FIELD, 0, {82, ER(5), 114, 14}, NULL, NULL, 0, &e_imap_f, UI_A_WIDE},
    {ID_E_IMAP_PORT, UI_FIELD, 0, {202, ER(5), 36, 14}, NULL, NULL, 0, &e_iport_f, UI_A_RIGHT},
    EL(6, "SMTP:"),
    {ID_E_SMTP, UI_FIELD, 0, {82, ER(6), 114, 14}, NULL, NULL, 0, &e_smtp_f, UI_A_WIDE},
    {ID_E_SMTP_PORT, UI_FIELD, 0, {202, ER(6), 36, 14}, NULL, NULL, 0, &e_sport_f, UI_A_RIGHT},
    EL(7, "Signature:"),
    {ID_E_SIG, UI_FIELD, 0, {82, ER(7), 156, 14}, NULL, NULL, 0, &e_sig_f, UI_A_WIDE},
    {ID_E_SENT, UI_CHECK, 0, {2, ER(8), 236, 16}, "Keep sent mail on the server", NULL, 0, NULL},
    {ID_E_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_E_CANCEL, UI_BUTTON, 0, {46, 220, 46, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_E_DELETE, UI_BUTTON, 0, {98, 220, 46, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_edit_form = {
    .title = e_title,
    .widgets = s_edit_w,
    .count = (int)(sizeof(s_edit_w) / sizeof(s_edit_w[0])),
};

/* ---- Preferences ----------------------------------------------------------------------- */

enum {
    ID_P_AUTO = 1,
    ID_P_CHECK,
    ID_P_NOTIFY,
    ID_P_SOUND,
    ID_P_KEEP,
    ID_P_SIZE,
    ID_P_OK,
    ID_P_CANCEL,
    ID_P_LABELS,
};

static const char *const s_check_items[] = {"15 minutes", "30 minutes", "hour", "4 hours"};
static const int s_check_vals[] = {15, 30, 60, 240};
static const char *const s_keep_items[] = {"7 days", "30 days", "90 days"};
static const int s_keep_vals[] = {7, 30, 90};
static const char *const s_size_items[] = {"25 KB", "50 KB", "100 KB", "250 KB"};
static const int s_size_vals[] = {25, 50, 100, 250};
static ui_list_t s_check_list = {s_check_items, 4, 0, 0, NULL};
static ui_list_t s_keep_list = {s_keep_items, 3, 0, 0, NULL};
static ui_list_t s_size_list = {s_size_items, 4, 0, 0, NULL};

#define PL(i, x, y, w, t)                                                                          \
    {(uint16_t)(ID_P_LABELS + (i)), UI_LABEL, UI_F_RIGHT, {x, y, w, 12}, t, &ui_font_bold, 0, NULL}

static ui_widget_t s_prefs_w[] = {
    {ID_P_AUTO, UI_CHECK, 0, {2, 22, 236, 16}, "Sync automatically over Wi-Fi", NULL, 0, NULL},
    PL(0, 20, 43, 50, "Every"),
    {ID_P_CHECK, UI_POPUP, 0, {74, 41, 120, 16}, NULL, NULL, 0, &s_check_list},
    {ID_P_NOTIFY, UI_CHECK, 0, {2, 60, 236, 16}, "Tell me about new mail", NULL, 0, NULL},
    {ID_P_SOUND, UI_CHECK, 0, {18, 77, 220, 16}, "With a sound or vibration", NULL, 0, NULL},
    PL(1, 2, 98, 84, "Keep mail:"),
    {ID_P_KEEP, UI_POPUP, 0, {90, 96, 120, 16}, NULL, NULL, 0, &s_keep_list},
    PL(2, 2, 118, 84, "Size limit:"),
    {ID_P_SIZE, UI_POPUP, 0, {90, 116, 120, 16}, NULL, NULL, 0, &s_size_list},
    {ID_P_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_P_CANCEL, UI_BUTTON, 0, {46, 220, 46, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};

static void prefs_draw(ui_form_t *f)
{
    (void)f;
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    static const char *const lines[] = {
        "Automatic sync uses Wi-Fi and the battery.",
        "Off: mail comes only when you tap Get Mail.",
        "Bigger messages are fetched in part. Inbox",
        "copies older than the time kept leave the",
        "card (not the server).",
    };
    for (int i = 0; i < 5; i++)
        ui_text_draw(&ui_font_small, 4, 144 + i * 12, lines[i], c);
}

static ui_form_t s_prefs_form = {
    .title = "Mail Preferences",
    .widgets = s_prefs_w,
    .count = (int)(sizeof(s_prefs_w) / sizeof(s_prefs_w[0])),
    .draw = prefs_draw,
};

/* ---- State ----------------------------------------------------------------------------- */

static int s_w_acct; /* account sending */
static int s_w_mode; /* MW_* */
static int s_w_box;  /* MW_EDIT: the original's folder and file */
static char s_w_file[20];
static char s_inrep[200], s_refs[600];
static bool s_dirty;
static uint16_t s_last_field = ID_W_TO; /* where Lookup puts an address */
static int s_edit_i;                    /* account being edited, -1 = new */
static char *s_lookup;                  /* LOOKUP_MAX entries of 100 bytes */
static const char **s_lookup_items;

static bool showing(const ui_form_t *f)
{
    return mui_current_form() == f;
}

bool mforms_showing(void)
{
    ui_form_t *f = mui_current_form();
    return f == &s_write_form || f == &s_details_form || f == &s_accts_form || f == &s_edit_form ||
           f == &s_prefs_form;
}

bool mwrite_init(void)
{
    s_text = os_app_alloc(TEXT_MAX);
    s_quote = os_app_alloc(QUOTE_MAX);
    s_lookup = os_app_alloc(LOOKUP_MAX * 100);
    s_lookup_items = os_app_alloc(LOOKUP_MAX * sizeof(char *));
    s_text_f.buf = s_text;
    return s_text && s_quote && s_lookup && s_lookup_items;
}

static void field_load(ui_field_t *f, const char *text)
{
    if (text != f->buf)
        snprintf(f->buf, f->cap, "%s", text);
    f->len = (uint16_t)strlen(f->buf);
    f->cursor = f->len;
    f->top = 0;
}

/* ---- Writing --------------------------------------------------------------------------- */

static void append(char *out, int cap, const char *s)
{
    int n = (int)strlen(out);
    snprintf(out + n, (size_t)(cap - n), "%s", s);
}

/* The account's own address (to leave it out of Reply to All). */
static void own_addr(char *out, int cap)
{
    const mail_acct_t *a = mail_acct_get(s_w_acct);
    const char *p = a ? a->from : "";
    char name[8];
    out[0] = 0;
    mime_addr_next(&p, name, sizeof(name), out, cap);
}

/* Adds the addresses of `list` to out, leaving out `skip1`, `skip2` and repeats. */
static void add_addrs(char *out, int cap, const char *list, const char *skip1, const char *skip2)
{
    const char *p = list;
    char name[80], email[100];
    while (mime_addr_next(&p, name, sizeof(name), email, sizeof(email))) {
        if (!email[0] || !strcasecmp(email, skip1) || !strcasecmp(email, skip2) ||
            strstr(out, email))
            continue;
        char one[200], fold[200];
        if (name[0])
            snprintf(one, sizeof(one), "%s <%s>", name, email);
        else
            snprintf(one, sizeof(one), "%s", email);
        mui_fold(one, fold, sizeof(fold));
        if ((int)(strlen(out) + strlen(fold) + 3) >= cap)
            break;
        if (out[0])
            append(out, cap, ", ");
        append(out, cap, fold);
    }
}

static void header_text(const char *m, int n, const char *name, char *out, int cap)
{
    char raw[600];
    out[0] = 0;
    if (mime_header(m, n, name, raw, sizeof(raw)) > 0) {
        char dec[600];
        mime_decode_words(raw, dec, sizeof(dec));
        mui_fold(dec, out, cap);
    }
}

/* The original's text (as shown: mui_fold) into s_quote. */
static int original_text(const char *msg, int len)
{
    mime_body_t b;
    char *tmp = s_quote + QUOTE_MAX / 2;
    mime_body(msg, len, tmp, QUOTE_MAX / 2, &b);
    mui_fold(tmp, s_quote, QUOTE_MAX / 2);
    return (int)strlen(s_quote);
}

static void add_signature(void)
{
    const mail_acct_t *a = mail_acct_get(s_w_acct);
    if (a && a->sig[0]) {
        char sig[100];
        mui_fold(a->sig, sig, sizeof(sig));
        append(s_text, TEXT_MAX, "\n\n-- \n");
        append(s_text, TEXT_MAX, sig);
    }
}

static void fill_reply(int mode, const char *msg, int len)
{
    mime_summary_t sum;
    memset(&sum, 0, sizeof(sum));
    mime_summary(msg, len, &sum);
    char subj[160], me[100], replyto[300], to[600], cc[600];
    mime_reply_subject(sum.subject, mode == MW_FORWARD ? "Fwd: " : "Re: ", subj, sizeof(subj));
    mui_fold(subj, s_subj, sizeof(s_subj));
    original_text(msg, len);
    char when[48] = "";
    {
        int64_t d;
        char ds[64];
        if (mime_header(msg, len, "Date", ds, sizeof(ds)) > 0 && mime_parse_date(ds, &d)) {
            dt_t t;
            dt_from_secs(tz_local(d), &t);
            char a[24], b[16];
            dt_format_date_long(t.year, t.month, t.day, a, sizeof(a));
            dt_format_time(t.hour, t.min, b, sizeof(b));
            snprintf(when, sizeof(when), "%s %s", a, b);
        }
    }
    char who[120];
    mui_fold(sum.from[0] ? sum.from : sum.from_addr, who, sizeof(who));
    s_text[0] = 0;
    if (mode == MW_FORWARD) {
        add_signature();
        char from[200];
        header_text(msg, len, "From", from, sizeof(from));
        header_text(msg, len, "To", to, sizeof(to));
        char sj[160];
        mui_fold(sum.subject, sj, sizeof(sj));
        snprintf(s_text + strlen(s_text), (size_t)(TEXT_MAX - (int)strlen(s_text)),
                 "\n\n---- Forwarded message ----\nFrom: %s\nDate: %s\nSubject: %s\nTo: %s\n\n",
                 from, when, sj, to);
        append(s_text, TEXT_MAX, s_quote);
        return;
    }
    /* To: Reply-To, or From. */
    own_addr(me, sizeof(me));
    header_text(msg, len, "Reply-To", replyto, sizeof(replyto));
    if (!replyto[0])
        header_text(msg, len, "From", replyto, sizeof(replyto));
    add_addrs(s_to, sizeof(s_to), replyto, "", "");
    if (mode == MW_REPLY_ALL) {
        header_text(msg, len, "To", to, sizeof(to));
        header_text(msg, len, "Cc", cc, sizeof(cc));
        char first[100] = "", nm[8];
        const char *p = s_to;
        mime_addr_next(&p, nm, sizeof(nm), first, sizeof(first));
        add_addrs(s_cc, sizeof(s_cc), to, me, first);
        add_addrs(s_cc, sizeof(s_cc), cc, me, first);
    }
    /* Threading. */
    snprintf(s_inrep, sizeof(s_inrep), "%s", sum.message_id);
    header_text(msg, len, "References", s_refs, sizeof(s_refs));
    if (sum.message_id[0] &&
        (int)(strlen(s_refs) + strlen(sum.message_id) + 2) < (int)sizeof(s_refs)) {
        if (s_refs[0])
            append(s_refs, sizeof(s_refs), " ");
        append(s_refs, sizeof(s_refs), sum.message_id);
    }
    /* The text: room to write, the signature, then the quote. */
    add_signature();
    char head[200];
    snprintf(head, sizeof(head), "\n\nOn %s, %s wrote:\n", when[0] ? when : "an earlier day", who);
    append(s_text, TEXT_MAX, head);
    int o = (int)strlen(s_text);
    const char *q = s_quote;
    while (*q && o < TEXT_MAX - 4) {
        s_text[o++] = '>';
        if (*q != '>')
            s_text[o++] = ' ';
        while (*q && *q != '\n' && o < TEXT_MAX - 2)
            s_text[o++] = *q++;
        if (*q == '\n')
            q++;
        s_text[o++] = '\n';
    }
    s_text[o < TEXT_MAX ? o : TEXT_MAX - 1] = 0;
}

static void fill_edit(const char *msg, int len)
{
    header_text(msg, len, "To", s_to, sizeof(s_to));
    header_text(msg, len, "Cc", s_cc, sizeof(s_cc));
    header_text(msg, len, "Bcc", s_bcc, sizeof(s_bcc));
    header_text(msg, len, "Subject", s_subj, sizeof(s_subj));
    header_text(msg, len, "In-Reply-To", s_inrep, sizeof(s_inrep));
    header_text(msg, len, "References", s_refs, sizeof(s_refs));
    original_text(msg, len);
    snprintf(s_text, TEXT_MAX, "%s", s_quote);
}

static void show_write(void)
{
    static const char *const titles[] = {"New Message", "Reply", "Reply to All", "Forward",
                                         "Edit Message"};
    snprintf(s_w_title, sizeof(s_w_title), "%s", titles[s_w_mode]);
    field_load(&s_to_f, s_to);
    field_load(&s_cc_f, s_cc);
    field_load(&s_subj_f, s_subj);
    field_load(&s_bcc_f, s_bcc);
    field_load(&s_text_f, s_text);
    s_text_f.cursor = 0;
    uint16_t focus = s_to[0] ? ID_W_TEXT : ID_W_TO;
    s_write_form.focus = focus;
    s_last_field = ID_W_TO;
    mui_show(&s_write_form);
}

void mwrite_open(int mode, const char *msg, int len, int box, const char *file)
{
    s_w_mode = mode;
    s_w_acct = mui_acct;
    s_w_box = box;
    snprintf(s_w_file, sizeof(s_w_file), "%s", file ? file : "");
    s_to[0] = s_cc[0] = s_bcc[0] = s_subj[0] = s_text[0] = 0;
    s_inrep[0] = s_refs[0] = 0;
    s_dirty = mode != MW_NEW;
    if (mode == MW_EDIT)
        fill_edit(msg, len);
    else if (mode != MW_NEW && msg)
        fill_reply(mode, msg, len);
    else
        add_signature();
    show_write();
}

void mwrite_open_to(const char *to)
{
    mwrite_open(MW_NEW, NULL, 0, 0, NULL);
    field_load(&s_to_f, to);
    s_write_form.focus = ID_W_SUBJ;
    mui_show(&s_write_form);
}

/* Checks every address; returns how many there are, or -1 after telling the user. */
static int check_addrs(const char *list)
{
    const char *p = list;
    char name[80], email[100];
    int n = 0;
    while (mime_addr_next(&p, name, sizeof(name), email, sizeof(email))) {
        const char *at = strchr(email, '@');
        if (!at || at == email || !strchr(at, '.') || strchr(email, ' ')) {
            char msg[200];
            snprintf(msg, sizeof(msg), "\"%s\" is not an e-mail address.", email[0] ? email : name);
            ui_alert(UI_ALERT_WARNING, "Send", msg, "OK");
            return -1;
        }
        n++;
    }
    return n;
}

static void remove_original(void)
{
    if (s_w_mode != MW_EDIT || !s_w_file[0])
        return;
    const mail_acct_t *a = mail_acct_get(s_w_acct);
    if (!a)
        return;
    if (s_w_box == MBOX_OUTBOX) {
        char name[24], path[HAL_FS_PATH_MAX];
        snprintf(name, sizeof(name), "%.*s.err", (int)strlen(s_w_file) - 4, s_w_file);
        if (mstore_path(a->id, MBOX_OUTBOX, name, path, (int)sizeof(path)) == 0)
            hal_fs_remove(path);
    }
    mstore_remove(a->id, s_w_box, s_w_file);
    s_w_file[0] = 0;
}

/* Writes what is on the screen into a folder. 0 or an error. */
static int save_to(int box)
{
    const mail_acct_t *a = mail_acct_get(s_w_acct);
    if (!a)
        return HAL_FS_EINVAL;
    fs_writer_t w;
    uint32_t num = mstore_next_num(a->id, box);
    int rc = mstore_create(a->id, box, num, &w);
    if (rc != 0)
        return rc;
    int64_t now = hal_rtc_get();
    mime_out_t o = {
        .from = a->from,
        .to = s_to,
        .cc = s_cc,
        .bcc = s_bcc,
        .subject = s_subj,
        .in_reply_to = s_inrep[0] ? s_inrep : NULL,
        .references = s_refs[0] ? s_refs : NULL,
        .text = s_text,
        .date = now,
        .offset_min = (int)((tz_local(now) - now) / 60),
        .rand = {hal_random(), hal_random()},
    };
    mime_write(&w, &o, NULL, 0);
    rc = fs_writer_commit(&w);
    if (rc == 0)
        remove_original();
    return rc;
}

static void close_write(int box)
{
    s_dirty = false;
    mui_box = box >= 0 ? box : mui_box;
    mui_show_list(NULL);
}

static void send(void)
{
    int n1 = check_addrs(s_to), n2, n3;
    if (n1 < 0 || (n2 = check_addrs(s_cc)) < 0 || (n3 = check_addrs(s_bcc)) < 0)
        return;
    if (n1 + n2 + n3 == 0) {
        ui_alert(UI_ALERT_WARNING, "Send", "Who is it to? Write an address in To.", "OK");
        s_write_form.focus = ID_W_TO;
        mui_show(&s_write_form);
        return;
    }
    if (save_to(MBOX_OUTBOX) != 0) {
        ui_alert(UI_ALERT_ERROR, "Send", "The message could not be saved. The card may be full.",
                 "OK");
        return;
    }
    mui_acct = s_w_acct;
    bool started = !mail_busy() && mail_check(s_w_acct, true);
    close_write(-1);
    if (!started && !mail_busy())
        ui_alert(UI_ALERT_INFO, "Send",
                 "The message is in the Outbox. It goes the next time Mail checks with Wi-Fi "
                 "on.",
                 "OK");
}

static void cancel(void)
{
    if (s_dirty || s_text_f.len > 0 || s_to_f.len > 0 || s_subj_f.len > 0) {
        bool sig_only = false;
        const mail_acct_t *a = mail_acct_get(s_w_acct);
        if (a && !s_to[0] && !s_subj[0] && s_w_mode == MW_NEW) {
            char sig[100];
            mui_fold(a->sig, sig, sizeof(sig));
            char only[120];
            snprintf(only, sizeof(only), "%s%s", sig[0] ? "\n\n-- \n" : "", sig);
            sig_only = !strcmp(s_text, only);
        }
        if (!sig_only) {
            int b = ui_alert(UI_ALERT_CONFIRM, "Cancel", "Keep this message in Drafts?",
                             "Keep|Discard|Back");
            if (b == 2 || b < 0)
                return;
            if (b == 0) {
                if (save_to(MBOX_DRAFTS) != 0) {
                    ui_alert(UI_ALERT_ERROR, MUI_TITLE, "The draft could not be saved.", "OK");
                    return;
                }
                close_write(MBOX_DRAFTS);
                return;
            }
        }
    }
    close_write(-1);
}

void mwrite_stop(void)
{
    if ((showing(&s_write_form) || showing(&s_details_form)) && (s_dirty || s_to[0] || s_subj[0]))
        save_to(MBOX_DRAFTS);
}

/* Contacts with an e-mail address, from Address Book, as "Name <addr>". */
static void lookup(void)
{
    int n = 0;
    size_t mark = os_app_heap_mark();
    if (addr_db_init() && addr_db_load() >= 0) {
        for (int pos = 0; pos < addr_db_count() && n < LOOKUP_MAX; pos++) {
            int rec = addr_db_sorted(pos);
            const char *em = addr_db_field(rec, ADDR_EMAIL);
            if (!em || !em[0] || addr_db_private(rec))
                continue;
            char name[64], one[100];
            const char *first = addr_db_field(rec, ADDR_FIRST),
                       *last = addr_db_field(rec, ADDR_LAST);
            snprintf(name, sizeof(name), "%s%s%s", first ? first : "",
                     first && first[0] && last && last[0] ? " " : "", last ? last : "");
            if (name[0])
                snprintf(one, sizeof(one), "%.50s <%.46s>", name, em);
            else
                snprintf(one, sizeof(one), "%.98s", em);
            mui_fold(one, s_lookup + n * 100, 100);
            s_lookup_items[n] = s_lookup + n * 100;
            n++;
        }
        addr_db_close();
    }
    os_app_heap_release(mark);
    if (n == 0) {
        ui_alert(UI_ALERT_INFO, "Lookup", "No one in Address Book has an e-mail address.", "OK");
        return;
    }
    ui_list_t list = {s_lookup_items, (int16_t)n, -1, 0, NULL};
    int pick = ui_popup_list(&list, ui_anchor_rect(ui_rect(10, 24, 220, 0), UI_A_WIDE), 12);
    if (pick < 0)
        return;
    uint16_t id = s_last_field == ID_W_CC ? ID_W_CC : ID_W_TO;
    ui_field_t *f = id == ID_W_CC ? &s_cc_f : &s_to_f;
    char *buf = f->buf;
    if (buf[0])
        append(buf, f->cap, ", ");
    append(buf, f->cap, s_lookup_items[pick]);
    field_load(f, buf);
    s_dirty = true;
    s_write_form.focus = id;
    mui_show(&s_write_form);
}

static void show_details(void)
{
    int n = mail_acct_count();
    for (int i = 0; i < n; i++)
        s_acct_items[i] = mail_acct_get(i)->name;
    s_from_list.count = (int16_t)n;
    s_from_list.sel = (int16_t)s_w_acct;
    ui_form_get(&s_details_form, ID_D_FROM)->text = n ? s_acct_items[s_w_acct] : "";
    field_load(&s_bcc_f, s_bcc);
    s_details_form.focus = ID_D_BCC;
    mui_show(&s_details_form);
}

static void write_handle(const evt_t *e)
{
    if (e->type == EVT_FLD_CHANGED) {
        s_dirty = true;
        return;
    }
    if (e->type != EVT_CTL_SELECT)
        return;
    switch (e->ctl.id) {
    case ID_W_SEND:
        send();
        break;
    case ID_W_CANCEL:
        cancel();
        break;
    case ID_W_DETAILS:
        show_details();
        break;
    case ID_W_LOOKUP:
        lookup();
        break;
    }
}

static void details_handle(const evt_t *e)
{
    if (e->type == EVT_FLD_CHANGED)
        s_dirty = true;
    else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_D_FROM)
        s_w_acct = e->ctl.value;
    else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_D_OK) {
        s_write_form.focus = ID_W_TEXT;
        mui_show(&s_write_form);
    }
}

/* ---- Accounts -------------------------------------------------------------------------- */

void maccts_open(void)
{
    int n = mail_acct_count();
    for (int i = 0; i < n; i++)
        s_acct_items[i] = mail_acct_get(i)->name;
    s_acct_list.count = (int16_t)n;
    s_acct_list.sel = -1;
    ui_form_show(&s_accts_form, ID_A_NEW, n < MAIL_ACCT_MAX);
    ui_form_get(&s_accts_form, ID_A_HINT)->text =
        n ? "Tap an account to change it." : "No accounts yet. Tap New to add one.";
    mui_show(&s_accts_form);
}

static void show_editor(int i, const mail_acct_t *a)
{
    s_edit_i = i;
    snprintf(e_title, sizeof(e_title), "%s", i < 0 ? "New Account" : "Edit Account");
    const char *p = a->from;
    char you[96] = "", addr[96] = "";
    mime_addr_next(&p, you, sizeof(you), addr, sizeof(addr));
    field_load(&e_name_f, a->name);
    field_load(&e_you_f, you);
    field_load(&e_addr_f, addr);
    field_load(&e_user_f, a->user);
    field_load(&e_imap_f, a->imap);
    field_load(&e_smtp_f, a->smtp);
    field_load(&e_sig_f, a->sig);
    char port[8];
    snprintf(port, sizeof(port), "%u", (unsigned)a->imap_port);
    field_load(&e_iport_f, a->imap_port ? port : "993");
    snprintf(port, sizeof(port), "%u", (unsigned)a->smtp_port);
    field_load(&e_sport_f, a->smtp_port ? port : "465");
    snprintf(e_pass, sizeof(e_pass), "%s", a->pass);
    snprintf(e_pass_text, sizeof(e_pass_text), "%s", e_pass[0] ? "********" : "Tap to set");
    ui_form_set_on(&s_edit_form, ID_E_SENT, a->sent_on_server);
    ui_form_show(&s_edit_form, ID_E_DELETE, i >= 0);
    s_edit_form.focus = i < 0 ? ID_E_YOU : 0;
    mui_show(&s_edit_form);
}

static void new_account(void)
{
    const char *items[16];
    int n = mail_preset_count < 16 ? mail_preset_count : 16;
    for (int i = 0; i < n; i++)
        items[i] = mail_presets[i].name;
    ui_list_t list = {items, (int16_t)n, -1, 0, NULL};
    int pick = ui_popup_list(&list, ui_rect(60, 30, 120, 0), n);
    if (pick < 0)
        return;
    mail_acct_t a;
    mail_acct_from_preset(&a, &mail_presets[pick]);
    show_editor(-1, &a);
    if (mail_presets[pick].note && mail_presets[pick].note[0])
        ui_alert(UI_ALERT_INFO, mail_presets[pick].name, mail_presets[pick].note, "OK");
}

static uint8_t sec_for_port(unsigned port)
{
    return port == 993 || port == 465 ? MAIL_SEC_TLS : MAIL_SEC_STARTTLS;
}

static void save_account(void)
{
    mail_acct_t a;
    const mail_acct_t *old = s_edit_i >= 0 ? mail_acct_get(s_edit_i) : NULL;
    if (old)
        a = *old;
    else
        memset(&a, 0, sizeof(a));
    const char *missing = !e_addr[0]   ? "your e-mail address"
                          : !e_imap[0] ? "the IMAP server"
                          : !e_smtp[0] ? "the SMTP server"
                                       : NULL;
    if (missing || !strchr(e_addr, '@')) {
        char msg[100];
        snprintf(msg, sizeof(msg), "Please fill in %s.", missing ? missing : "your e-mail address");
        ui_alert(UI_ALERT_WARNING, e_title, msg, "OK");
        return;
    }
    unsigned ip = (unsigned)atoi(e_iport), sp = (unsigned)atoi(e_sport);
    if (ip == 0 || ip > 65535 || sp == 0 || sp > 65535) {
        ui_alert(UI_ALERT_WARNING, e_title, "A port is a number from 1 to 65535.", "OK");
        return;
    }
    snprintf(a.name, sizeof(a.name), "%.23s", e_name[0] ? e_name : e_addr);
    if (e_you[0])
        snprintf(a.from, sizeof(a.from), "%.40s <%.50s>", e_you, e_addr);
    else
        snprintf(a.from, sizeof(a.from), "%s", e_addr);
    snprintf(a.user, sizeof(a.user), "%s", e_user[0] ? e_user : e_addr);
    snprintf(a.pass, sizeof(a.pass), "%s", e_pass);
    snprintf(a.imap, sizeof(a.imap), "%s", e_imap);
    snprintf(a.smtp, sizeof(a.smtp), "%s", e_smtp);
    snprintf(a.sig, sizeof(a.sig), "%s", e_sig);
    a.imap_port = (uint16_t)ip;
    a.smtp_port = (uint16_t)sp;
    a.imap_sec = sec_for_port(ip);
    a.smtp_sec = sec_for_port(sp);
    a.sent_on_server = ui_form_is_on(&s_edit_form, ID_E_SENT);
    if (mail_acct_put(s_edit_i, &a) < 0) {
        ui_alert(UI_ALERT_ERROR, e_title, "The account could not be saved.", "OK");
        return;
    }
    maccts_open();
}

static void delete_account(void)
{
    const mail_acct_t *a = mail_acct_get(s_edit_i);
    if (!a || mail_busy())
        return;
    char msg[160];
    snprintf(msg, sizeof(msg),
             "Delete %s and all its mail on this card? The server keeps its copy.", a->name);
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Account", msg, "Delete|Cancel") != 0)
        return;
    char id[MAIL_ACCT_ID_MAX];
    snprintf(id, sizeof(id), "%s", a->id);
    mail_acct_delete(s_edit_i);
    mstore_remove_account(id);
    mui_acct = 0;
    maccts_open();
}

static void edit_handle(const evt_t *e)
{
    if (e->type != EVT_CTL_SELECT)
        return;
    switch (e->ctl.id) {
    case ID_E_PASS: {
        char pw[96];
        snprintf(pw, sizeof(pw), "%s", e_pass);
        if (ui_prompt_secret("Password", "Password or app password:", pw, sizeof(pw))) {
            snprintf(e_pass, sizeof(e_pass), "%s", pw);
            snprintf(e_pass_text, sizeof(e_pass_text), "%s", e_pass[0] ? "********" : "Tap to set");
        }
        mui_show(&s_edit_form);
        break;
    }
    case ID_E_OK:
        save_account();
        break;
    case ID_E_CANCEL:
        maccts_open();
        break;
    case ID_E_DELETE:
        delete_account();
        break;
    }
}

static void accts_handle(const evt_t *e)
{
    if (e->type == EVT_LST_SELECT && e->ctl.id == ID_A_LIST) {
        const mail_acct_t *a = mail_acct_get(e->ctl.value);
        if (a)
            show_editor(e->ctl.value, a);
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_A_NEW) {
        new_account();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_A_DONE) {
        mui_show_list(NULL);
    }
}

/* ---- Preferences ----------------------------------------------------------------------- */

static int index_of(const int *vals, int n, int v)
{
    int best = 0;
    for (int i = 0; i < n; i++)
        if (vals[i] <= v)
            best = i;
    return best;
}

static void set_popup(uint16_t id, ui_list_t *l, int sel)
{
    l->sel = (int16_t)sel;
    ui_form_get(&s_prefs_form, id)->text = l->items[sel];
}

/* The "Every ..." row, shown only while automatic sync is on. */
static void show_interval(bool on)
{
    uint8_t f = on ? 0 : UI_F_HIDDEN;
    ui_form_get(&s_prefs_form, ID_P_CHECK)->flags = f;
    ui_form_get(&s_prefs_form, ID_P_LABELS)->flags = (uint8_t)(UI_F_RIGHT | f);
}

/* The sound only counts with the alert. */
static void show_sound(bool on)
{
    ui_widget_t *w = ui_form_get(&s_prefs_form, ID_P_SOUND);
    w->flags = (uint8_t)((w->flags & ~UI_F_HIDDEN) | (on ? 0 : UI_F_HIDDEN));
}

static void prefs_fill(void)
{
    const mail_prefs_t *p = mail_prefs();
    set_popup(ID_P_CHECK, &s_check_list, index_of(s_check_vals, 4, p->check_min));
    set_popup(ID_P_KEEP, &s_keep_list, index_of(s_keep_vals, 3, p->keep_days));
    ui_form_set_on(&s_prefs_form, ID_P_AUTO, p->auto_sync);
    ui_form_set_on(&s_prefs_form, ID_P_NOTIFY, p->notify);
    ui_form_set_on(&s_prefs_form, ID_P_SOUND, p->alert != MAIL_ALERT_NONE);
    show_sound(p->notify);
    show_interval(p->auto_sync);
    set_popup(ID_P_SIZE, &s_size_list, index_of(s_size_vals, 4, p->max_kb));
}

static void prefs_save(void)
{
    mail_prefs_t p = *mail_prefs();
    p.check_min = s_check_vals[s_check_list.sel];
    p.auto_sync = ui_form_is_on(&s_prefs_form, ID_P_AUTO);
    p.notify = ui_form_is_on(&s_prefs_form, ID_P_NOTIFY);
    bool sound = ui_form_is_on(&s_prefs_form, ID_P_SOUND);
    if (sound != (p.alert != MAIL_ALERT_NONE)) { /* which one: Settings > Sounds */
        p.alert = sound ? MAIL_ALERT_SOUND : MAIL_ALERT_NONE;
    }
    p.keep_days = s_keep_vals[s_keep_list.sel];
    p.max_kb = s_size_vals[s_size_list.sel];
    if (mail_prefs_set(&p) != 0)
        ui_alert(UI_ALERT_ERROR, "Mail Preferences", "The preferences could not be saved.",
                 "OK");
}

void mprefs_open(void)
{
    prefs_fill();
    mui_show(&s_prefs_form);
}

/* The same page from Settings > Apps, as a dialog (os_app_t.settings). */
bool mprefs_dialog(void)
{
    ui_form_t *f = &s_prefs_form;
    bool ok = false;
    evt_t e;
    prefs_fill();
    f->track = -1;
    f->focus = 0;
    ui_form_draw(f);
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(f);
            continue;
        }
        if (ui_form_handle(f, &e))
            continue;
        if (e.type == EVT_CTL_SELECT && e.ctl.id == ID_P_AUTO) {
            show_interval(e.ctl.value != 0);
            ui_form_draw(f);
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == ID_P_OK) {
            ok = true;
            break;
        } else if ((e.type == EVT_CTL_SELECT && e.ctl.id == ID_P_CANCEL) ||
                   (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        }
    }
    if (ok)
        prefs_save();
    evt_post_simple(EVT_REDRAW);
    return ok;
}

static void prefs_handle(const evt_t *e)
{
    if (e->type != EVT_CTL_SELECT)
        return;
    if (e->ctl.id == ID_P_AUTO) { /* the interval only matters while it is on */
        show_interval(e->ctl.value != 0);
        mui_show(&s_prefs_form);
        return;
    }
    if (e->ctl.id == ID_P_NOTIFY) {
        show_sound(e->ctl.value != 0);
        mui_show(&s_prefs_form);
        return;
    }
    if (e->ctl.id == ID_P_OK) {
        prefs_save();
        mui_show_list(NULL);
    } else if (e->ctl.id == ID_P_CANCEL) {
        mui_show_list(NULL);
    }
}

/* ---- Events ---------------------------------------------------------------------------- */

bool mforms_handle(const evt_t *e)
{
    ui_form_t *f = mui_current_form();
    if (!mforms_showing())
        return false;
    bool used = ui_form_handle(f, e);
    if (f == &s_write_form && (s_write_form.focus == ID_W_TO || s_write_form.focus == ID_W_CC))
        s_last_field = s_write_form.focus;
    if (used)
        return true;
    if (f == &s_write_form)
        write_handle(e);
    else if (f == &s_details_form)
        details_handle(e);
    else if (f == &s_accts_form)
        accts_handle(e);
    else if (f == &s_edit_form)
        edit_handle(e);
    else if (f == &s_prefs_form)
        prefs_handle(e);
    return true;
}
