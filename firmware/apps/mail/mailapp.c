/*
 * mail — the Mail app (docs/mail.md "The app"): a list of the messages in one folder of
 * one account, and a message screen. Writing, accounts and preferences are in
 * mail_forms.c. The sending and checking itself is the service's (os/mail.c), which keeps
 * running when the app is closed.
 *
 * List: the account (when there is more than one) and folder popups in the title bar, two
 * lines a message (sender in bold while unread, date or time; subject), New, Get Mail
 * (Stop while a check runs) and a status line.
 * Message: the header (tap it for every address and the date), the text, attachments and
 * "partial message" notes at its end; Done, Reply, Fwd, Delete. Opening an Inbox message
 * marks it read; the service tells the server at the next check.
 */
#include "apps/mail/mailapp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/mail/mail_ui.h"
#include "apps/reader/reader_text.h"
#include "hal.h"
#include "os/open.h"
#include "os/dt.h"
#include "os/find.h"
#include "os/mail.h"
#include "os/mime.h"
#include "os/readtext.h"
#include "os/tz.h"
#include "pda.h"

#define TAG       "mailapp"
#define LIST_MAX  500
#define RAW_MAX   (256 * 1024 + 8192) /* the biggest partial download, and its header */
#define BODY_MAX  (64 * 1024)
#define LINES_MAX 6000

int mui_acct;
int mui_box;

enum {
    CMD_NEW = 1,
    CMD_GET,
    CMD_EMPTY_TRASH,
    CMD_ACCOUNTS,
    CMD_PREFS,
    CMD_ABOUT,
    CMD_REPLY_ALL,
    CMD_FORWARD,
    CMD_UNREAD,
    CMD_DELETE,
    CMD_SPEAK,
};

/* ---- List form ------------------------------------------------------------------------ */

enum { ID_TABLE = 1, ID_SCROLL, ID_NEW, ID_GET, ID_STATUS, ID_ACCT, ID_BOX };

#define ROW_H     24
#define LIST_Y    18
#define LIST_ROWS 8

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void list_draw(ui_form_t *f);

static const uint8_t s_cols[] = {0};
static ui_table_t s_table = {0, 1, 0, -1, ROW_H, s_cols, list_cell, NULL, ID_SCROLL};
static ui_scroll_t s_scroll;
static char s_status[64];
static const char *s_acct_items[MAIL_ACCT_MAX];
static ui_list_t s_acct_list = {s_acct_items, 0, 0, 0, NULL};
static const char *const s_box_items[] = {"Inbox", "Outbox", "Drafts", "Sent", "Trash"};
static ui_list_t s_box_list = {s_box_items, MBOX_COUNT, 0, 0, NULL};

static ui_widget_t s_list_w[] = {
    {ID_TABLE,
     UI_TABLE,
     0,
     {0, LIST_Y, 228, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_table,
     UI_A_FILL},
    {ID_SCROLL,
     UI_SCROLL,
     0,
     {230, LIST_Y, 10, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_scroll,
     UI_A_RIGHT | UI_A_TALL},
    {ID_NEW, UI_BUTTON, 0, {4, 220, 36, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_GET, UI_BUTTON, 0, {46, 220, 58, 18}, "Get Mail", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_STATUS,
     UI_LABEL,
     UI_F_RIGHT,
     {108, 224, 130, 11},
     s_status,
     &ui_font_small,
     0,
     NULL,
     UI_A_BOTTOM | UI_A_WIDE},
    {ID_ACCT, UI_POPUP, UI_F_HIDDEN, {78, 0, 84, 16}, NULL, NULL, 0, &s_acct_list, UI_A_RIGHT},
    {ID_BOX, UI_POPUP, 0, {166, 0, 72, 16}, "Inbox", NULL, 0, &s_box_list, UI_A_RIGHT},
};

static const ui_menu_item_t s_list_msg_items[] = {
    {CMD_NEW, "New Message", 'N'},
    {CMD_GET, "Get Mail", 'G'},
    {CMD_EMPTY_TRASH, "Empty Trash", 0},
};
static const ui_menu_item_t s_opt_items[] = {
    {CMD_ACCOUNTS, "Accounts...", 0},
    {CMD_PREFS, "Preferences...", 'R'},
    {CMD_ABOUT, "About Mail", 0},
};
static const ui_menu_t s_list_menus[] = {{"Message", s_list_msg_items, 3},
                                         {"Options", s_opt_items, 3}};
static const ui_menubar_t s_list_menubar = {s_list_menus, 2};

static ui_form_t s_list_form = {
    .title = MUI_TITLE,
    .widgets = s_list_w,
    .count = 7,
    .menu = &s_list_menubar,
    .draw = list_draw,
};

/* ---- Message form ---------------------------------------------------------------------- */

enum { ID_BODY = 1, ID_BODY_SCROLL, ID_DONE, ID_REPLY, ID_FWD, ID_DEL, ID_HEAD };

#define BODY_X 2
#define BODY_W 226

static void msg_draw(ui_form_t *f);
static void head_draw(ui_widget_t *w);
static bool head_handle(ui_widget_t *w, const evt_t *e);
static void body_draw(ui_widget_t *w);
static bool body_handle(ui_widget_t *w, const evt_t *e);

static char s_msg_title[32];
static ui_scroll_t s_body_scroll;
static bool head_spot(ui_widget_t *w, int i, ui_rect_t *r);
static ui_gadget_t s_head_gadget = {head_draw, head_handle, head_spot, 0};
static ui_gadget_t s_body_gadget = {body_draw, body_handle};

static ui_widget_t s_msg_w[] = {
    {ID_HEAD, UI_GADGET, 0, {0, 18, 240, 30}, NULL, NULL, 0, &s_head_gadget, UI_A_WIDE},
    {ID_BODY, UI_GADGET, UI_F_HOLD, {BODY_X, 50, BODY_W, 166}, NULL, NULL, 0, &s_body_gadget, UI_A_FILL},
    {ID_BODY_SCROLL,
     UI_SCROLL,
     0,
     {230, 50, 10, 166},
     NULL,
     NULL,
     0,
     &s_body_scroll,
     UI_A_RIGHT | UI_A_TALL},
    {ID_DONE, UI_BUTTON, 0, {4, 220, 40, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_REPLY, UI_BUTTON, 0, {50, 220, 42, 18}, "Reply", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_FWD, UI_BUTTON, 0, {98, 220, 34, 18}, "Fwd", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_DEL, UI_BUTTON, 0, {138, 220, 46, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
};

/* Not const: Read Aloud says Stop Reading while it reads. */
static ui_menu_item_t s_msg_items[] = {
    {CMD_REPLY_ALL, "Reply to All", 'A'},   {CMD_FORWARD, "Forward", 'F'},
    {CMD_UNREAD, "Mark Unread", 'U'},       {CMD_SPEAK, "Read Aloud", 0},
    {0, NULL, 0},                           {CMD_DELETE, "Delete Message...", 'D'},
};
#define SPEAK_ITEM 3
static const ui_menu_t s_msg_menus[] = {{"Message", s_msg_items, 6}, {"Options", s_opt_items, 3}};
static const ui_menubar_t s_msg_menubar = {s_msg_menus, 2};

static ui_form_t s_msg_form = {
    .title = s_msg_title,
    .widgets = s_msg_w,
    .count = 7,
    .menu = &s_msg_menubar,
    .draw = msg_draw,
};

/* ---- State ----------------------------------------------------------------------------- */

static ui_form_t *s_form;
static mstore_msg_t *s_msgs; /* LIST_MAX, app heap */
static int s_n;
static char *s_scratch; /* 4 KB */
static char *s_raw;     /* RAW_MAX: the message open */
static int s_raw_n;
static char *s_body; /* BODY_MAX: its text, then the notes */
static int s_body_n;
static int32_t *s_lines; /* LINES_MAX line starts in s_body, each with its emphasis state */
static int s_nlines;
static bool s_marks; /* the body came from HTML: _italic_ and **bold** marks in it */

#define LINE_POS(v) ((v) & 0xFFFFFF)
#define LINE_EM(v)  ((int)((uint32_t)(v) >> 24) - 1) /* RT_PLAIN or RT_EM_* */
static int s_top;   /* first body line shown */
static int s_hl_at, s_hl_len; /* the word read aloud, in s_body (os/readtext.h) */
static int s_cur;   /* message open (index in s_msgs) */
static bool s_full; /* full header */
static mime_summary_t s_sum;
static char s_to[160], s_cc[160], s_date[40], s_err[200];
static int s_find_ref = -1;
static bool s_started;

/* ---- Helpers --------------------------------------------------------------------------- */

void mui_fold(const char *in, char *out, int cap)
{
    int n = (int)strlen(in), o = 0;
    for (int i = 0; i < n && o < cap - 1;) {
        int used = 1;
        const char *a = rt_char(in + i, n - i, &used);
        int al = (int)strlen(a);
        if (o + al >= cap)
            break;
        memcpy(out + o, a, (size_t)al);
        o += al;
        i += used > 0 ? used : 1;
    }
    out[o] = 0;
}

static const mail_acct_t *acct(void)
{
    return mail_acct_get(mui_acct);
}

static void format_when(int64_t utc, char *out, int cap)
{
    dt_t t, now;
    dt_from_secs(tz_local(utc), &t);
    dt_from_secs(tz_now(), &now);
    if (t.year == now.year && t.month == now.month && t.day == now.day) {
        dt_format_time(t.hour, t.min, out, cap);
    } else if (t.year == now.year) {
        dt_format_month_day(t.month, t.day, out, cap);
    } else {
        dt_format_date_short(t.year, t.month, t.day, out, cap);
    }
}

void mui_status_text(char *out, int cap)
{
    mail_status_t st;
    mail_status(&st);
    if (st.state != MAIL_IDLE) {
        snprintf(out, (size_t)cap, "%s", st.text);
        return;
    }
    const char *err = mail_last_error(mui_acct);
    int64_t last = mail_last_check(mui_acct);
    if (err[0]) {
        snprintf(out, (size_t)cap, "%s", err);
    } else if (st.text[0] && !last) {
        snprintf(out, (size_t)cap, "%s", st.text);
    } else if (last) {
        char w[24];
        format_when(last, w, sizeof(w));
        snprintf(out, (size_t)cap, "Checked %s", w);
    } else {
        out[0] = 0;
    }
}

static void update_status(bool draw)
{
    char full[64];
    mui_status_text(full, sizeof(full));
    /* Cut to the label's width with "..." (a right-aligned label is not clipped). */
    ui_widget_t *st = ui_form_get(&s_list_form, ID_STATUS);
    int w = st->r.w;
    if (ui_text_width(&ui_font_small, full) > w) {
        int fit = ui_text_fit(&ui_font_small, full, w - ui_text_width(&ui_font_small, "..."));
        while (fit > 0 && full[fit - 1] == ' ')
            fit--;
        snprintf(s_status, sizeof(s_status), "%.*s...", fit, full);
    } else {
        snprintf(s_status, sizeof(s_status), "%s", full);
    }
    ui_widget_t *g = ui_form_get(&s_list_form, ID_GET);
    g->text = mail_busy() ? "Stop" : "Get Mail";
    if (draw && s_form == &s_list_form) {
        ui_form_draw_widget(&s_list_form, ID_STATUS);
        ui_form_draw_widget(&s_list_form, ID_GET);
    }
}

static void speak_stop(void);

void mui_show(ui_form_t *f)
{
    if (f != &s_msg_form) {
        speak_stop(); /* the message is left */
    }
    s_form = f;
    ui_form_draw(f);
    ui_form_sync_scrollbars(f);
}

/* ---- List ------------------------------------------------------------------------------ */

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)col;
    if (row >= s_n)
        return;
    const mstore_msg_t *m = &s_msgs[row];
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    char when[24], who[64], subj[96];
    format_when(m->date, when, sizeof(when));
    bool to_side = mui_box == MBOX_OUTBOX || mui_box == MBOX_DRAFTS || mui_box == MBOX_SENT;
    char tmp[60];
    snprintf(tmp, sizeof(tmp), "%s%s", to_side ? "To: " : "", to_side ? m->to : m->from);
    mui_fold(tmp, who, sizeof(who));
    mui_fold(m->subject[0] ? m->subject : "(no subject)", subj, sizeof(subj));
    int ww = ui_text_width(&ui_font_small, when);
    ui_text_draw(&ui_font_small, r.x + r.w - 2 - ww, r.y + 3, when, fg);
    const ui_font_t *f = (m->flags & MSTORE_UNSEEN) ? &ui_font_bold : &ui_font_std;
    ui_text_draw_trunc(f, r.x + 4, r.y, who[0] ? who : "(nobody)", r.w - ww - 12, fg);
    int x = r.x + 4;
    if (m->flags & MSTORE_PARTIAL)
        x = ui_text_draw(&ui_font_small, x, r.y + 12, "[part] ", fg);
    ui_text_draw_trunc(&ui_font_small, x, r.y + 12, subj, r.x + r.w - 4 - x, fg);
    if (!sel && row + 1 < s_n)
        ui_draw_dotted_hline(r.x + 2, r.y + r.h - 1, r.w - 4, ui_role(UI_ROLE_TEXT));
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    ui_rect_t a = ui_anchor_rect(ui_rect(0, 90, 228, 16), UI_A_WIDE | UI_A_VCENTER);
    ui_rect_t b = ui_anchor_rect(ui_rect(0, 108, 228, 11), UI_A_WIDE | UI_A_VCENTER);
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    if (!hal_fs_mounted("/sd")) {
        ui_draw_text_centered(&ui_font_std, a, "No card.", c);
        ui_draw_text_centered(&ui_font_small, b, "Mail is saved on the SD card.", c);
    } else if (mail_acct_count() == 0) {
        ui_draw_text_centered(&ui_font_std, a, "No mail account yet.", c);
        ui_draw_text_centered(&ui_font_small, b, "Tap Get Mail to check for new mail.", c);
    } else if (s_n == 0) {
        static const char *const empty[] = {"No messages.", "Nothing to send.", "No drafts.",
                                            "No sent messages.", "Trash is empty."};
        ui_draw_text_centered(&ui_font_std, a, empty[mui_box], c);
    }
}

static void load_list(void)
{
    s_n = 0;
    const mail_acct_t *a = acct();
    if (!a || !hal_fs_mounted("/sd"))
        return;
    int n = mstore_list(a->id, mui_box, mui_box == MBOX_INBOX ? mail_state(mui_acct) : NULL, s_msgs,
                        LIST_MAX, s_scratch, 4096);
    s_n = n > 0 ? n : 0;
}

static void setup_popups(void)
{
    int n = mail_acct_count();
    for (int i = 0; i < n; i++)
        s_acct_items[i] = mail_acct_get(i)->name;
    s_acct_list.count = (int16_t)n;
    if (mui_acct >= n)
        mui_acct = 0;
    s_acct_list.sel = (int16_t)mui_acct;
    ui_widget_t *w = ui_form_get(&s_list_form, ID_ACCT);
    w->text = n ? s_acct_items[mui_acct] : "";
    w->flags = n > 1 ? 0 : UI_F_HIDDEN;
    s_box_list.sel = (int16_t)mui_box;
    ui_form_get(&s_list_form, ID_BOX)->text = s_box_items[mui_box];
}

void mui_show_list(const char *select)
{
    setup_popups();
    load_list();
    int at = -1;
    for (int i = 0; select && i < s_n; i++)
        if (!strcmp(s_msgs[i].file, select))
            at = i;
    s_table.rows = (int16_t)s_n;
    s_table.sel = -1;
    if (at >= 0 && (at < s_table.top || at >= s_table.top + LIST_ROWS))
        s_table.top = (int16_t)(at - LIST_ROWS / 2);
    if (s_table.top > s_n - LIST_ROWS)
        s_table.top = (int16_t)(s_n - LIST_ROWS);
    if (s_table.top < 0)
        s_table.top = 0;
    update_status(false);
    s_list_form.focus = 0;
    mui_show(&s_list_form);
}

static void list_page(int dir)
{
    int top = s_table.top + dir * (LIST_ROWS - 1);
    top = top > s_n - LIST_ROWS ? s_n - LIST_ROWS : top;
    top = top < 0 ? 0 : top;
    if (top != s_table.top) {
        s_table.top = (int16_t)top;
        ui_form_draw_widget(&s_list_form, ID_TABLE);
        ui_form_sync_scrollbars(&s_list_form);
    }
}

static void get_mail(void)
{
    if (mail_acct_count() == 0) {
        maccts_open();
        return;
    }
    if (mail_busy()) {
        mail_cancel();
    } else if (!mail_check(-1, false)) {
        if (hal_wifi_state() != HAL_WIFI_CONNECTED)
            ui_alert(UI_ALERT_INFO, "Get Mail",
                     "Not connected to Wi-Fi. Connect in Settings > Wi-Fi.", "OK");
    }
    update_status(true);
}

/* ---- Message --------------------------------------------------------------------------- */

static int visible_lines(void)
{
    ui_widget_t *w = ui_form_get(&s_msg_form, ID_BODY);
    return w->r.h / ui_font_std.line_height;
}

static void add_note(const char *s)
{
    for (; *s && s_body_n < BODY_MAX - 2; s++) {
        if (s_marks && (*s == '*' || *s == '_' || *s == '\\'))
            s_body[s_body_n++] = '\\'; /* a file name's marks shown as they are */
        s_body[s_body_n++] = *s;
    }
    s_body[s_body_n] = 0;
}

static void size_text(uint32_t bytes, char *out, int cap)
{
    if (bytes < 1024)
        snprintf(out, (size_t)cap, "%lu bytes", (unsigned long)bytes);
    else if (bytes < 1024 * 1024)
        snprintf(out, (size_t)cap, "%lu KB", (unsigned long)((bytes + 1023) / 1024));
    else
        snprintf(out, (size_t)cap, "%lu.%lu MB", (unsigned long)(bytes / (1024 * 1024)),
                 (unsigned long)(bytes % (1024 * 1024) * 10 / (1024 * 1024)));
}

static void layout_body(void)
{
    s_nlines = 0;
    int pos = 0, em = s_marks ? 0 : RT_PLAIN;
    rt_line_t l;
    ui_widget_t *w = ui_form_get(&s_msg_form, ID_BODY);
    while (s_nlines < LINES_MAX &&
           rt_line_marks(&ui_font_std, &ui_font_bold, s_body, s_body_n, pos, false, false, em,
                         false, w->r.w - 2, &l)) {
        s_lines[s_nlines++] = (int32_t)((uint32_t)pos | (uint32_t)(l.emph + 1) << 24);
        pos = l.next;
        /* each line starts plain ("#" is never a heading here: not a paragraph start) */
        em = s_body[pos - 1] == '\n' ? (s_marks ? 0 : RT_PLAIN) : l.emph_next;
    }
}

static int head_height(void)
{
    int lh = ui_font_std.line_height;
    if (!s_full)
        return 2 * lh + 2;
    return (s_cc[0] ? 5 : 4) * lh + 2;
}

static void place_body(void)
{
    ui_form_layout(&s_msg_form);
    ui_widget_t *h = ui_form_get(&s_msg_form, ID_HEAD);
    ui_widget_t *b = ui_form_get(&s_msg_form, ID_BODY);
    ui_widget_t *s = ui_form_get(&s_msg_form, ID_BODY_SCROLL);
    int bottom = b->r.y + b->r.h;
    h->r.h = (int16_t)head_height();
    b->r.y = s->r.y = (int16_t)(h->r.y + h->r.h + 3);
    b->r.h = s->r.h = (int16_t)(bottom - b->r.y);
}

static void sync_body_scroll(void)
{
    int max = s_nlines - visible_lines();
    max = max < 0 ? 0 : max;
    ui_scroll_set(&s_msg_form, ID_BODY_SCROLL, s_top, 0, max, visible_lines() - 1);
}

static void scroll_body(int top)
{
    int max = s_nlines - visible_lines();
    top = top > max ? max : top;
    top = top < 0 ? 0 : top;
    if (top != s_top) {
        s_top = top;
        ui_form_draw_widget(&s_msg_form, ID_BODY);
        sync_body_scroll();
    }
}

static void head_line(int x, int y, int w, const char *label, const char *value, bool bold)
{
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    int vx = x + ui_text_draw(&ui_font_bold, x, y, label, c) - x + 4;
    if (vx < x + 34)
        vx = x + 34;
    char v[200];
    mui_fold(value, v, sizeof(v));
    ui_text_draw_trunc(bold ? &ui_font_bold : &ui_font_std, vx, y, v, x + w - vx, c);
}

static void head_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h + 2, ui_role(UI_ROLE_FORM_BG));
    int lh = ui_font_std.line_height, y = r.y;
    bool out_side = mui_box == MBOX_OUTBOX || mui_box == MBOX_DRAFTS || mui_box == MBOX_SENT;
    char from[200];
    if (s_full) {
        if (s_sum.from[0] && strcmp(s_sum.from, s_sum.from_addr))
            snprintf(from, sizeof(from), "%s <%s>", s_sum.from, s_sum.from_addr);
        else
            snprintf(from, sizeof(from), "%s", s_sum.from_addr);
        head_line(r.x + 2, y, r.w - 4, "From:", from, false);
        y += lh;
        head_line(r.x + 2, y, r.w - 4, "To:", s_to, false);
        y += lh;
        if (s_cc[0]) {
            head_line(r.x + 2, y, r.w - 4, "Cc:", s_cc, false);
            y += lh;
        }
        head_line(r.x + 2, y, r.w - 4, "Date:", s_date, false);
        y += lh;
        head_line(r.x + 2, y, r.w - 4, "Subj:", s_sum.subject, true);
    } else {
        char when[24];
        format_when(s_cur >= 0 ? s_msgs[s_cur].date : 0, when, sizeof(when));
        int ww = ui_text_width(&ui_font_small, when);
        ui_text_draw(&ui_font_small, r.x + r.w - 2 - ww, y + 3, when, c);
        if (out_side) {
            char to[160];
            mime_addr_display(s_to, to, sizeof(to));
            head_line(r.x + 2, y, r.w - ww - 8, "To:", to, false);
        } else {
            head_line(r.x + 2, y, r.w - ww - 8,
                      "From:", s_sum.from[0] ? s_sum.from : s_sum.from_addr, false);
        }
        y += lh;
        head_line(r.x + 2, y, r.w - 4, "Subj:", s_sum.subject[0] ? s_sum.subject : "(no subject)",
                  true);
    }
    ui_fb_hline(r.x, r.y + r.h + 1, r.w, c);
}

static bool head_spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    *r = w->r;
    return i == 0;
}

static bool head_handle(ui_widget_t *w, const evt_t *e)
{
    (void)w;
    if (e->type == EVT_PEN_UP) {
        s_full = !s_full;
        place_body();
        layout_body();
        s_top = 0;
        mui_show(&s_msg_form);
        sync_body_scroll();
    }
    return true;
}

/* Body line `line` (shown at row i), with the word read aloud in the selection's colours. */
static void body_line(const ui_widget_t *w, int i, int line)
{
    ui_rect_t r = w->r;
    int lh = ui_font_std.line_height, y = r.y + i * lh;
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    rt_line_t l;
    int pos = LINE_POS(s_lines[line]), x0, x1;
    if (!rt_line_marks(&ui_font_std, &ui_font_bold, s_body, s_body_n, pos, false, false,
                       LINE_EM(s_lines[line]), false, r.w - 2, &l)) {
        return;
    }
    rt_draw(&ui_font_std, &ui_font_bold, r.x, y, s_body, &l, c);
    if (s_hl_len && rt_span(&ui_font_std, &ui_font_bold, s_body, &l, s_hl_at, s_hl_at + s_hl_len,
                            &x0, &x1)) {
        ui_color_t fg = ui_role(UI_ROLE_SELECT_TEXT), bg = ui_role(UI_ROLE_SELECT_BG);
        for (int py = y; py < y + lh; py++) {
            for (int px = r.x + x0 - 1; px < r.x + x1 + 1; px++) {
                ui_fb_set_pixel(px, py, ui_fb_get_pixel(px, py) == c ? fg : bg);
            }
        }
    }
}

static void body_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    int n = visible_lines();
    for (int i = 0; i < n && s_top + i < s_nlines; i++) {
        body_line(w, i, s_top + i);
    }
}

/* The body line holding byte `at`. */
static int body_line_of(int at)
{
    int line = 0;
    for (int i = 0; i < s_nlines && LINE_POS(s_lines[i]) <= at; i++) {
        line = i;
    }
    return line;
}

/* The lines holding bytes [at, at + len) drawn again, if they are shown. */
static void body_redraw_span(int at, int len)
{
    ui_widget_t *w = ui_form_get(&s_msg_form, ID_BODY);
    int lh = ui_font_std.line_height, n = visible_lines();
    if (len <= 0 || s_form != &s_msg_form) {
        return;
    }
    for (int line = body_line_of(at); line < s_nlines && LINE_POS(s_lines[line]) < at + len; line++) {
        int i = line - s_top;
        if (i >= 0 && i < n) {
            ui_fb_fill_rect(w->r.x, w->r.y + i * lh, w->r.w, lh, ui_role(UI_ROLE_FORM_BG));
            body_line(w, i, line);
        }
    }
}

/* The word heard is now [at, at + len) (len 0: none): shown, the body scrolled to it. */
static void body_heard(int at, int len)
{
    int old_at = s_hl_at, old_len = s_hl_len;
    s_hl_at = at;
    s_hl_len = len;
    if (s_form != &s_msg_form) {
        return;
    }
    int line = len ? body_line_of(at) : s_top;
    if (line < s_top || line >= s_top + visible_lines()) {
        int max = s_nlines - visible_lines();
        s_top = line > max ? (max < 0 ? 0 : max) : line;
        ui_form_draw_widget(&s_msg_form, ID_BODY);
        sync_body_scroll();
        return;
    }
    body_redraw_span(old_at, old_len);
    body_redraw_span(at, len);
}

static void speak_stop(void)
{
    s_msg_items[SPEAK_ITEM].label = "Read Aloud";
    if (readtext_on()) {
        readtext_stop();
    }
    if (s_hl_len) {
        body_heard(0, 0);
    }
}

/* Read Aloud: the message from the first line shown. */
static void speak_start(void)
{
    int from = s_top < s_nlines ? LINE_POS(s_lines[s_top]) : 0;
    bool ok = readtext_start(s_body, s_body_n, from);
    mui_show(&s_msg_form); /* the "Loading voice..." box gone */
    sync_body_scroll();
    if (ok && readtext_on()) {
        s_msg_items[SPEAK_ITEM].label = "Stop Reading";
    }
}

/* The body held: copy it or some of it, as written (without the HTML's marks). */
static void body_hold(void)
{
    size_t mark = os_app_heap_mark();
    char *t = os_app_alloc_raw((size_t)s_body_n + 1);
    if (t) {
        int n = 0;
        for (int i = 0; i < s_body_n; i++) {
            char c = s_body[i];
            if (s_marks && c == '\\' && i + 1 < s_body_n) {
                c = s_body[++i]; /* an escaped mark: the character itself */
            } else if (s_marks && (c == '*' || c == '_')) {
                continue;
            }
            t[n++] = c;
        }
        t[n] = '\0';
        ui_text_hold_menu(t);
    }
    os_app_heap_release(mark);
}

static bool body_handle(ui_widget_t *w, const evt_t *e)
{
    (void)w;
    (void)e;
    return false;
}

static void msg_draw(ui_form_t *f)
{
    (void)f;
}

static void set_msg_buttons(void)
{
    bool unsent = mui_box == MBOX_OUTBOX || mui_box == MBOX_DRAFTS;
    ui_widget_t *rep = ui_form_get(&s_msg_form, ID_REPLY);
    rep->text = unsent ? "Edit" : "Reply";
    ui_form_show(&s_msg_form, ID_FWD, !unsent);
    ui_widget_t *del = ui_form_get(&s_msg_form, ID_DEL);
    del->r.x = (int16_t)(unsent ? 98 : 138);
}

static void show_msg(int i)
{
    speak_stop(); /* another message */
    const mail_acct_t *a = acct();
    if (!a || i < 0 || i >= s_n)
        return;
    s_cur = i;
    mstore_msg_t *m = &s_msgs[i];
    s_raw_n = mstore_read(a->id, mui_box, m->file, s_raw, RAW_MAX);
    if (s_raw_n < 0) {
        ui_alert(UI_ALERT_ERROR, MUI_TITLE, "Couldn't open this message.", "OK");
        mui_show_list(NULL);
        return;
    }
    memset(&s_sum, 0, sizeof(s_sum));
    mime_summary(s_raw, s_raw_n, &s_sum);
    char raw[400];
    s_to[0] = s_cc[0] = s_date[0] = 0;
    if (mime_header(s_raw, s_raw_n, "To", raw, sizeof(raw)) > 0)
        mime_decode_words(raw, s_to, sizeof(s_to));
    if (mime_header(s_raw, s_raw_n, "Cc", raw, sizeof(raw)) > 0)
        mime_decode_words(raw, s_cc, sizeof(s_cc));
    {
        dt_t t;
        dt_from_secs(tz_local(m->date), &t);
        char d[24], tm[16];
        dt_format_date_long(t.year, t.month, t.day, d, sizeof(d));
        dt_format_time(t.hour, t.min, tm, sizeof(tm));
        snprintf(s_date, sizeof(s_date), "%s %s", d, tm);
    }

    mime_body_t b;
    s_body_n = mime_body_marks(s_raw, s_raw_n, s_body, BODY_MAX - 1024, &b);
    s_marks = b.html;
    while (s_body_n > 0 && (s_body[s_body_n - 1] == '\n' || s_body[s_body_n - 1] == ' '))
        s_body_n--;
    s_body[s_body_n] = 0;
    char note[260], sz[24];
    if (mui_box == MBOX_OUTBOX) {
        mail_send_error(mui_acct, m->file, s_err, sizeof(s_err));
        if (s_err[0]) {
            snprintf(note, sizeof(note), "\n\n[Not sent: %s]", s_err);
            add_note(note);
        }
    }
    if (b.truncated)
        add_note("\n\n[The rest is too long to show here.]");
    char pv[24];
    if (mime_header(s_raw, s_raw_n, "X-Almanac-Partial", pv, sizeof(pv)) > 0) {
        size_text((uint32_t)strtoul(pv, NULL, 10), sz, sizeof(sz));
        snprintf(note, sizeof(note), "\n\n[Partial message: %s on the server.]", sz);
        add_note(note);
    } else if (b.cut) {
        add_note("\n\n[Partial message.]");
    }
    for (int k = 0; k < b.n_attach; k++) {
        size_text(b.attach[k].size, sz, sizeof(sz));
        snprintf(note, sizeof(note), "%s[Attachment: %s, %s]", k == 0 ? "\n\n" : "\n",
                 b.attach[k].name[0] ? b.attach[k].name : b.attach[k].type, sz);
        add_note(note);
    }
    if (b.more_attach) {
        snprintf(note, sizeof(note), "\n[%d more attachments]", b.more_attach);
        add_note(note);
    }

    if (mui_box == MBOX_INBOX && (m->flags & MSTORE_UNSEEN)) {
        mail_mark_seen(mui_acct, m->num, true);
        m->flags &= (uint8_t)~MSTORE_UNSEEN;
    }
    snprintf(s_msg_title, sizeof(s_msg_title), "Message %d of %d", i + 1, s_n);
    s_full = false;
    set_msg_buttons();
    place_body();
    layout_body();
    s_top = 0;
    s_msg_form.focus = 0;
    mui_show(&s_msg_form);
    sync_body_scroll();
}

static void delete_msg(bool ask)
{
    if (s_cur < 0 || s_cur >= s_n)
        return;
    const char *q =
        mui_box == MBOX_TRASH ? "Permanently delete this message?" : "Delete this message?";
    if (ask && ui_alert(UI_ALERT_CONFIRM, "Delete Message", q, "OK|Cancel") != 0)
        return;
    if (mail_delete(mui_acct, mui_box, s_msgs[s_cur].file) != 0) {
        ui_alert(UI_ALERT_ERROR, MUI_TITLE, "Couldn't delete the message.", "OK");
        return;
    }
    int at = s_cur;
    mui_show_list(NULL);
    if (at < s_n) {
        s_table.top = (int16_t)(at - LIST_ROWS / 2 < 0 ? 0 : at - LIST_ROWS / 2);
        mui_show_list(s_msgs[at].file);
    }
}

static void reply(int mode)
{
    if (mui_box == MBOX_OUTBOX || mui_box == MBOX_DRAFTS) {
        mwrite_open(MW_EDIT, s_raw, s_raw_n, mui_box, s_msgs[s_cur].file);
        return;
    }
    mwrite_open(mode, s_raw, s_raw_n, mui_box, s_msgs[s_cur].file);
}

/* ---- Find ------------------------------------------------------------------------------ */

static void mail_search(const char *text, find_hit_fn hit, void *ctx)
{
    mstore_msg_t *list = os_app_alloc(LIST_MAX * sizeof(*list));
    char *scratch = os_app_alloc(4096);
    if (!list || !scratch || !hal_fs_mounted("/sd"))
        return;
    static const int boxes[] = {MBOX_INBOX, MBOX_SENT, MBOX_OUTBOX, MBOX_DRAFTS};
    for (int a = 0; a < mail_acct_count(); a++) {
        for (int k = 0; k < 4; k++) {
            int n =
                mstore_list(mail_acct_get(a)->id, boxes[k], NULL, list, LIST_MAX, scratch, 4096);
            for (int i = 0; i < n; i++) {
                char label[96], who[48];
                mui_fold(list[i].subject, label, sizeof(label));
                mui_fold(boxes[k] == MBOX_INBOX ? list[i].from : list[i].to, who, sizeof(who));
                if (!find_match(label, text) && !find_match(who, text))
                    continue;
                char row[150];
                snprintf(row, sizeof(row), "%s: %s", who, label[0] ? label : "(no subject)");
                if (!hit(ctx, row, (a << 24) | (boxes[k] << 20) | i))
                    return;
            }
        }
    }
}

static void mail_find_open(int ref)
{
    s_find_ref = ref;
}

void mail_find_setup(void)
{
    static const find_source_t src = {"Mail", &mail_app, mail_search, mail_find_open};
    find_register(&src);
}

/* ---- App ------------------------------------------------------------------------------- */

static void about(void)
{
    ui_alert(UI_ALERT_INFO, "About Mail",
             "Messages are saved as .eml files in PDA/mail on the SD card. Accounts and passwords stay on the device.",
             "OK");
}

static char s_open_to[100];

void mail_open_to(const char *address)
{
    snprintf(s_open_to, sizeof(s_open_to), "%s", address);
    os_switch_app(&mail_app);
}

static void mail_start(void)
{
    s_msgs = os_app_alloc_raw(LIST_MAX * sizeof(*s_msgs));
    s_scratch = os_app_alloc(4096);
    s_raw = os_app_alloc_raw(RAW_MAX);
    s_body = os_app_alloc(BODY_MAX);
    s_lines = os_app_alloc(LINES_MAX * sizeof(*s_lines));
    if (!s_msgs || !s_scratch || !s_raw || !s_body || !s_lines || !mwrite_init()) {
        ui_alert(UI_ALERT_ERROR, MUI_TITLE, "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    s_started = true;
    s_cur = -1;
    s_table.top = 0;
    int ref = s_find_ref;
    s_find_ref = -1;
    if (ref >= 0) {
        mui_acct = ref >> 24;
        mui_box = (ref >> 20) & 0xF;
        mui_show_list(NULL);
        show_msg(ref & 0xFFFFF);
        return;
    }
    mui_show_list(NULL);
    open_kind_t kind;
    const char *given = open_take(&mail_app, &kind); /* a mailto: link, or text sent here */
    if (given) {
        char to[100] = "", subj[120] = "";
        char *body = os_app_alloc(PDA_SHARE_MAX); /* (kept till Mail stops: the form's after it) */
        if (body) {
            if (kind == OPEN_URL) {
                open_url_target(given, to, sizeof(to));
                open_url_param(given, "subject", subj, sizeof(subj));
                open_url_param(given, "body", body, PDA_SHARE_MAX);
            } else {
                snprintf(body, PDA_SHARE_MAX, "%s", given);
            }
            mwrite_open_with(to, subj, body);
        }
    } else if (s_open_to[0]) {
        mwrite_open_to(s_open_to);
        s_open_to[0] = '\0';
    }
}

static void mail_stop(void)
{
    if (readtext_on()) {
        readtext_stop();
    }
    if (!s_started)
        return;
    s_started = false;
    mwrite_stop();
}

static void command(int id)
{
    switch (id) {
    case CMD_NEW:
        if (mail_acct_count() == 0)
            maccts_open();
        else
            mwrite_open(MW_NEW, NULL, 0, 0, NULL);
        break;
    case CMD_GET:
        get_mail();
        break;
    case CMD_EMPTY_TRASH:
        if (acct() && ui_alert(UI_ALERT_CONFIRM, "Empty Trash",
                               "Permanently delete all messages in Trash?", "OK|Cancel") == 0) {
            mstore_empty_trash(acct()->id, 0xFFFFFFFFu);
            mui_show_list(NULL);
        }
        break;
    case CMD_ACCOUNTS:
        maccts_open();
        break;
    case CMD_PREFS:
        mprefs_open();
        break;
    case CMD_ABOUT:
        about();
        break;
    case CMD_REPLY_ALL:
        reply(MW_REPLY_ALL);
        break;
    case CMD_FORWARD:
        reply(MW_FORWARD);
        break;
    case CMD_UNREAD:
        if (mui_box == MBOX_INBOX && s_cur >= 0) {
            mail_mark_seen(mui_acct, s_msgs[s_cur].num, false);
            mui_show_list(s_msgs[s_cur].file);
        }
        break;
    case CMD_SPEAK:
        if (readtext_on()) {
            speak_stop();
        } else {
            speak_start();
        }
        break;
    case CMD_DELETE:
        delete_msg(true);
        break;
    }
}

static void mail_app_handle(const evt_t *e)
{
    if (e->type == EVT_MAIL) {
        update_status(true);
        bool saved =
            e->ctl.id == MAIL_EV_DONE || (e->ctl.id == MAIL_EV_PROGRESS && e->ctl.value == 1);
        if (saved && s_form == &s_list_form) {
            mui_show_list(NULL);
        }
        return;
    }
    if (e->type == EVT_SPEECH) {
        int at = 0, len = 0, r = readtext_event(e, &at, &len);
        if (r == READTEXT_WORD) {
            body_heard(at, len);
        } else if (r == READTEXT_END) {
            speak_stop();
        }
        return;
    }
    if (mforms_showing()) {
        if (e->type == EVT_REDRAW) {
            ui_form_draw(s_form);
            ui_form_sync_scrollbars(s_form);
            return;
        }
        mforms_handle(e);
        return;
    }
    if (e->type == EVT_REDRAW) {
        if (s_form == &s_msg_form) {
            mui_show(&s_msg_form);
            sync_body_scroll();
        } else {
            mui_show(s_form);
        }
        return;
    }
    if (ui_form_handle(s_form, e))
        return;
    if (e->type == EVT_MENU) {
        command(e->ctl.id);
        return;
    }
    if (s_form == &s_list_form) {
        if (e->type == EVT_TBL_SELECT && e->ctl.value < s_n) {
            show_msg(e->ctl.value);
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_NEW) {
            command(CMD_NEW);
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_GET) {
            get_mail();
        } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_BOX) {
            mui_box = e->ctl.value;
            s_table.top = 0;
            mui_show_list(NULL);
        } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_ACCT) {
            mui_acct = e->ctl.value;
            s_table.top = 0;
            mui_show_list(NULL);
        } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
            list_page(e->key.code == KEY_UP ? -1 : 1);
        }
    } else {
        if (e->type == EVT_ROW_HOLD && e->ctl.id == ID_BODY) {
            body_hold();
        } else if (e->type == EVT_CTL_SELECT) {
            switch (e->ctl.id) {
            case ID_DONE:
                mui_show_list(s_msgs[s_cur].file);
                break;
            case ID_REPLY:
                reply(MW_REPLY);
                break;
            case ID_FWD:
                reply(MW_FORWARD);
                break;
            case ID_DEL:
                delete_msg(true);
                break;
            }
        } else if (e->type == EVT_SCL_CHANGED && e->ctl.id == ID_BODY_SCROLL) {
            s_top = e->ctl.value;
            ui_form_draw_widget(&s_msg_form, ID_BODY);
        } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
            int page = visible_lines() - 1;
            scroll_body(s_top + (e->key.code == KEY_UP ? -page : page));
        }
    }
}

/* mail_forms.c needs the form pointer to know whose events are whose. */
ui_form_t *mui_current_form(void)
{
    return s_form;
}

static const char *mail_bg_label(void)
{
    return mail_busy() ? "Stop Checking" : NULL;
}

const os_app_t mail_app = {
    .name = "mail",
    .title = "Mail",
    .start = mail_start,
    .handle = mail_app_handle,
    .stop = mail_stop,
    .draw_icon = icon_mail,
    .flags = OS_APP_NEEDS_CARD | OS_APP_RECEIVES,
    .categories = PDA_CAT_COMMUNICATION,
    .settings = mprefs_dialog,
    .opens = "mailto:",
    .bg_label = mail_bg_label,
    .bg_stop = mail_cancel,
};
