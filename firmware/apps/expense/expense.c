/*
 * expense — Expenses: what was spent, when, on what (expense_db.h, a CSV file on the card).
 *
 * The list shows one period (this month, last month, this year, or everything), newest
 * first, with its total. Tap a row to edit it, New (or just write a number) to add one.
 * Export writes the period shown to PDA/export/ as its own CSV file, for an expense
 * report. Every change is saved at once.
 */
#include "apps/expense/expense.h"

#include <stdio.h>
#include <string.h>

#include "apps/expense/expense_db.h"
#include "apps/icons.h"
#include "hal.h"
#include "os/dt.h"
#include "os/beam.h"
#include "os/qr_act.h"
#include "os/tz.h"
#include "os/tr.h"
#include "ui/form.h"
#include "ui/pick.h"
#include "pda.h"

enum { CMD_NEW = 1, CMD_EXPORT, CMD_DELETE, CMD_ABOUT };

static const ui_menu_item_t s_opt_items[] = {{CMD_ABOUT, "About Expenses", 0}};

/* ---- List view ------------------------------------------------------------------------- */

enum { ID_TABLE = 1, ID_TABLE_SCROLL, ID_NEW, ID_SHOW, ID_TOTAL_L, ID_TOTAL, ID_RO };

#define ROW_H     16
#define LIST_Y    20
#define LIST_ROWS 11
#define COL_DATE  0
#define COL_CAT   1
#define COL_AMT   2

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void list_draw(ui_form_t *f);

static const uint8_t s_cols[] = {50, 0, 82}; /* the category takes the rest (96 in 240) */
static ui_table_t s_table = {0, 3, 0, -1, ROW_H, s_cols, list_cell, NULL, ID_TABLE_SCROLL};
static ui_scroll_t s_table_scroll;

enum { SHOW_MONTH, SHOW_LAST_MONTH, SHOW_YEAR, SHOW_ALL };
static const char *const s_show_items[] = {"This Month", "Last Month", "This Year", "All"};
static ui_list_t s_show_list = {s_show_items, 4, 0, 0, NULL};
static char s_total[24];

static const ui_widget_t s_list_w0[] = {
    {ID_TABLE, UI_TABLE, 0, {0, LIST_Y, 228, LIST_ROWS * ROW_H}, NULL, NULL, 0, &s_table, UI_A_WIDE | UI_A_TALL},
    {ID_TABLE_SCROLL,
     UI_SCROLL,
     0,
     {230, LIST_Y, 10, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_table_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_NEW, UI_BUTTON, 0, {4, 220, 40, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_SHOW, UI_POPUP, 0, {52, 221, 90, 16}, "This Month", NULL, 0, &s_show_list, UI_A_BOTTOM},
    {ID_TOTAL_L, UI_LABEL, UI_F_RIGHT, {100, 200, 60, 16}, "Total:", &ui_font_bold, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_TOTAL, UI_LABEL, UI_F_RIGHT, {160, 200, 76, 16}, NULL, &ui_font_bold, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_RO,
     UI_LABEL,
     UI_F_HIDDEN,
     {4, 203, 96, 11},
     "Read-only",
     &ui_font_small,
     0,
     NULL, UI_A_BOTTOM},
};

static const ui_menu_item_t s_list_rec[] = {{CMD_NEW, "New Expense", 'N'},
                                            {CMD_EXPORT, "Export to CSV...", 'X'}};
static const ui_menu_t s_list_menus[] = {{"Record", s_list_rec, 2}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_list_menubar = {s_list_menus, 2};

static ui_widget_t *s_list_w; /* copies of the templates on the app heap (SRAM is tight) */
static ui_widget_t *s_edit_w;

static ui_form_t s_list_form = {
    .title = "Expenses",
    .count = (int)(sizeof(s_list_w0) / sizeof(s_list_w0[0])),
    .menu = &s_list_menubar,
    .draw = list_draw,
};

/* ---- Edit view ------------------------------------------------------------------------- */

enum {
    ID_DATE_L = 1,
    ID_DATE,
    ID_AMT_L,
    ID_AMT,
    ID_CAT_L,
    ID_CAT,
    ID_PAY_L,
    ID_PAY,
    ID_VEND_L,
    ID_VEND,
    ID_NOTE_L,
    ID_NOTE,
    ID_OK,
    ID_CANCEL,
    ID_DEL,
};

/* The form's text, on the app heap. */
typedef struct {
    char date[24], amt[16], cat[EXP_TEXT_MAX], pay[EXP_TEXT_MAX], vend[EXP_TEXT_MAX],
        note[EXP_TEXT_MAX];
} edit_text_t;
static edit_text_t *s_t;
#define s_date_text (s_t->date)
#define s_amt       (s_t->amt)
#define s_cat       (s_t->cat)
#define s_pay       (s_t->pay)
#define s_vend      (s_t->vend)
#define s_note      (s_t->note)
static ui_field_t s_amt_field = {NULL, sizeof(((edit_text_t *)0)->amt), 0, 0, 0, false, true, 0};
static ui_field_t s_vend_field = {NULL, EXP_TEXT_MAX, 0, 0, 0, false, true, 0};
static ui_field_t s_note_field = {NULL, EXP_TEXT_MAX, 0, 0, 0, true, true, 0};
static ui_list_t s_cat_list = {NULL, 0, 0, 0, NULL};
static ui_list_t s_pay_list = {NULL, 0, 0, 0, NULL};

#define LBL(id, y, text) {id, UI_LABEL, UI_F_RIGHT, {4, y, 70, 16}, text, &ui_font_bold, 0, NULL}

static const ui_widget_t s_edit_w0[] = {
    LBL(ID_DATE_L, 24, "Date:"),
    {ID_DATE, UI_BUTTON, 0, {80, 23, 120, 17}, NULL, NULL, 0, NULL},
    LBL(ID_AMT_L, 48, "Amount:"),
    {ID_AMT, UI_FIELD, 0, {80, 48, 100, 16}, NULL, NULL, 0, &s_amt_field},
    LBL(ID_CAT_L, 72, "Category:"),
    {ID_CAT, UI_POPUP, 0, {80, 72, 150, 16}, NULL, NULL, 0, &s_cat_list, UI_A_WIDE},
    LBL(ID_PAY_L, 96, "Paid by:"),
    {ID_PAY, UI_POPUP, 0, {80, 96, 150, 16}, NULL, NULL, 0, &s_pay_list, UI_A_WIDE},
    LBL(ID_VEND_L, 120, "Vendor:"),
    {ID_VEND, UI_FIELD, 0, {80, 120, 156, 16}, NULL, NULL, 0, &s_vend_field, UI_A_WIDE},
    LBL(ID_NOTE_L, 144, "Note:"),
    {ID_NOTE, UI_FIELD, 0, {80, 144, 156, 48}, NULL, NULL, 0, &s_note_field, UI_A_WIDE},
    {ID_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CANCEL, UI_BUTTON, 0, {46, 220, 56, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_DEL, UI_BUTTON, 0, {108, 220, 56, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
};

static const ui_menu_item_t s_edit_rec[] = {{CMD_DELETE, "Delete Expense...", 'D'}};
static const ui_menu_t s_edit_menus[] = {{"Record", s_edit_rec, 1}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_edit_menubar = {s_edit_menus, 2};

static ui_form_t s_edit_form = {
    .title = "Expense",
    .count = (int)(sizeof(s_edit_w0) / sizeof(s_edit_w0[0])),
    .menu = &s_edit_menubar,
};

/* ---- State ----------------------------------------------------------------------------- */

static ui_form_t *s_form;
static int16_t *s_map; /* list row -> record index (the period, newest first); app heap */
static int s_rows;
static int s_cur = -1; /* record being edited, -1 = new */
static int32_t s_edit_date;
static int s_last_cat, s_last_pay; /* a new expense starts with the last choices */

static int32_t today(void)
{
    return dt_day_of(tz_now());
}

static void period(int show, int32_t *from, int32_t *to)
{
    int y, m, d;
    dt_civil_from_days(today(), &y, &m, &d);
    switch (show) {
    case SHOW_MONTH:
        *from = dt_days_from_civil(y, m, 1);
        *to = *from + dt_days_in_month(y, m) - 1;
        break;
    case SHOW_LAST_MONTH:
        m = m == 1 ? 12 : m - 1;
        y = m == 12 ? y - 1 : y;
        *from = dt_days_from_civil(y, m, 1);
        *to = *from + dt_days_in_month(y, m) - 1;
        break;
    case SHOW_YEAR:
        *from = dt_days_from_civil(y, 1, 1);
        *to = dt_days_from_civil(y, 12, 31);
        break;
    default:
        *from = INT32_MIN;
        *to = INT32_MAX;
        break;
    }
}

static void save(void)
{
    if (exp_db_save() < 0 && exp_db_writable()) {
        ui_alert(UI_ALERT_ERROR, "Expenses", "Couldn't save changes. The SD card may be full.",
                 "OK");
    }
}

/* ---- List ------------------------------------------------------------------------------ */

/* Rebuilds the row map and the total for the period shown. */
static void build_rows(void)
{
    int32_t from, to;
    period(s_show_list.sel, &from, &to);
    int64_t total = 0;
    s_rows = 0;
    for (int i = exp_db_count() - 1; i >= 0; i--) {
        int32_t d = exp_db_date(i);
        if (d >= from && d <= to) {
            s_map[s_rows++] = (int16_t)i;
            total += exp_db_cents(i);
        }
    }
    if (total > EXP_CENTS_MAX || total < -EXP_CENTS_MAX) {
        total = total > 0 ? EXP_CENTS_MAX : -EXP_CENTS_MAX;
    }
    exp_format_amount((int32_t)total, true, s_total, sizeof(s_total));
}

static int index_in(const char *const *list, int n, const char *s)
{
    for (int i = 0; i < n; i++) {
        if (strcmp(list[i], s) == 0) {
            return i;
        }
    }
    return -1;
}

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    if (row < 0 || row >= s_rows) {
        return;
    }
    int i = s_map[row];
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const ui_font_t *f = &ui_font_std;
    int ty = ui_text_center_y(f, r.y, r.h);
    char s[24];
    switch (col) {
    case COL_DATE: {
        int y, m, d;
        dt_civil_from_days(exp_db_date(i), &y, &m, &d);
        dt_format_month_day(m, d, s, sizeof(s));
        ui_text_draw(f, r.x + 2, ty, s, fg);
        break;
    }
    case COL_CAT: {
        const char *c = exp_db_category(i);
        int std = index_in(exp_categories, exp_category_count, c);
        c = std >= 0 ? exp_categories[std] : c;
        ui_text_draw_trunc(f, r.x + 2, ty, *c ? c : "-", r.w - 4, fg);
        break;
    }
    case COL_AMT:
        exp_format_amount(exp_db_cents(i), true, s, sizeof(s));
        ui_text_draw(f, r.x + r.w - 2 - ui_text_width(f, s), ty, s, fg);
        break;
    }
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    ui_rect_t line = ui_anchor_rect(ui_rect(100, 197, 136, 1), UI_A_BOTTOM | UI_A_RIGHT);
    ui_fb_hline(line.x, line.y, line.w, ui_role(UI_ROLE_FRAME));
    if (s_rows == 0) {
        bool rw = exp_db_writable();
        const char *what = !rw                   ? "Couldn't read any expenses."
                           : exp_db_count() == 0 ? "No expenses yet."
                                                 : "No expenses in this period.";
        ui_draw_text_centered(&ui_font_std, ui_anchor_rect(ui_rect(0, 90, 240, 16), UI_A_WIDE | UI_A_VCENTER), what, ui_role(UI_ROLE_TEXT));
        ui_draw_text_centered(&ui_font_small, ui_anchor_rect(ui_rect(0, 110, 240, 11), UI_A_WIDE | UI_A_VCENTER),
                              rw ? "Tap New to add one." : "Fix PDA/expenses.csv on a computer.",
                              ui_role(UI_ROLE_TEXT));
    }
}

static void show_list(int select)
{
    s_form = &s_list_form;
    build_rows();
    s_table.rows = (int16_t)s_rows;
    s_table.sel = -1;
    int row = -1;
    for (int r = 0; r < s_rows; r++) {
        if (s_map[r] == select) {
            row = r;
        }
    }
    if (row >= 0 && (row < s_table.top || row >= s_table.top + LIST_ROWS)) {
        s_table.top = (int16_t)(row - LIST_ROWS / 2);
    }
    int max_top = s_table.rows - LIST_ROWS;
    s_table.top = (int16_t)(s_table.top > max_top ? max_top : s_table.top);
    s_table.top = (int16_t)(s_table.top < 0 ? 0 : s_table.top);
    s_list_w[3].text = s_show_items[s_show_list.sel];
    s_list_w[6].flags = exp_db_writable() ? UI_F_HIDDEN : 0;
    s_list_w[5].text = s_total;
    s_list_w[2].flags = exp_db_writable() ? 0 : UI_F_DISABLED;
    ui_form_draw(&s_list_form);
    ui_form_sync_scrollbars(&s_list_form);
}

static void list_page(int dir)
{
    int max_top = s_table.rows - LIST_ROWS;
    int top = s_table.top + dir * (LIST_ROWS - 1);
    top = top > max_top ? max_top : top;
    top = top < 0 ? 0 : top;
    if (top != s_table.top) {
        s_table.top = (int16_t)top;
        ui_form_draw_widget(&s_list_form, ID_TABLE);
        ui_form_sync_scrollbars(&s_list_form);
    }
}

static void export_period(void)
{
    int32_t from, to;
    period(s_show_list.sel, &from, &to);
    int y, m, d;
    dt_civil_from_days(today(), &y, &m, &d);
    char name[24];
    switch (s_show_list.sel) {
    case SHOW_LAST_MONTH:
        m = m == 1 ? 12 : m - 1;
        y = m == 12 ? y - 1 : y;
        /* fall through */
    case SHOW_MONTH:
        snprintf(name, sizeof(name), "%04d-%02d", y, m);
        break;
    case SHOW_YEAR:
        snprintf(name, sizeof(name), "%04d", y);
        break;
    default:
        snprintf(name, sizeof(name), "all");
        break;
    }
    char path[HAL_FS_PATH_MAX], msg[120];
    snprintf(path, sizeof(path), EXP_EXPORT_DIR "/expenses-%s.csv", name);
    int n = exp_db_export(path, from, to);
    if (n < 0) {
        ui_alert(UI_ALERT_ERROR, "Export", "Couldn't write the file. The SD card may be full.",
                 "OK");
        return;
    }
    snprintf(msg, sizeof(msg), n == 1 ? tr("%d expense exported to PDA/export/expenses-%s.csv on the SD card.")
                    : tr("%d expenses exported to PDA/export/expenses-%s.csv on the SD card."),
             n, name);
    ui_alert(UI_ALERT_INFO, "Export", msg, "OK");
}

/* ---- Edit ------------------------------------------------------------------------------ */

static void set_date_text(void)
{
    int y, m, d;
    dt_civil_from_days(s_edit_date, &y, &m, &d);
    dt_format_date_wday(y, m, d, s_date_text, sizeof(s_date_text));
}

static void set_field(ui_field_t *f, const char *text)
{
    snprintf(f->buf, f->cap, "%s", text);
    f->len = (uint16_t)strlen(f->buf);
    f->cursor = f->len;
    f->top = 0;
}

/* The built-in choices are constants, so they show in the user's language (os/tr.h); what
 * another program wrote in the file shows as it is. */
static void show_choices(void)
{
    int c = index_in(exp_categories, exp_category_count, s_cat);
    int p = index_in(exp_payments, exp_payment_count, s_pay);
    s_edit_w[5].text = c >= 0 ? exp_categories[c] : s_cat;
    s_edit_w[7].text = p >= 0 ? exp_payments[p] : s_pay;
}

static void show_edit(int index)
{
    exp_rec_t r;
    bool have = index >= 0 && exp_db_get(index, &r);
    if (!have) {
        memset(&r, 0, sizeof(r));
        r.date = today();
        snprintf(r.category, sizeof(r.category), "%s", exp_categories[s_last_cat]);
        snprintf(r.payment, sizeof(r.payment), "%s", exp_payments[s_last_pay]);
    }
    s_cur = have ? index : -1;
    s_form = &s_edit_form;
    s_edit_date = r.date;
    set_date_text();
    if (have) {
        exp_format_amount(r.cents, false, s_amt, sizeof(s_amt));
    } else {
        s_amt[0] = '\0';
    }
    set_field(&s_amt_field, s_amt);
    snprintf(s_cat, sizeof(s_cat), "%s", r.category);
    snprintf(s_pay, sizeof(s_pay), "%s", r.payment);
    s_cat_list.sel = (int16_t)index_in(exp_categories, exp_category_count, s_cat);
    s_pay_list.sel = (int16_t)index_in(exp_payments, exp_payment_count, s_pay);
    show_choices();
    set_field(&s_vend_field, r.vendor);
    set_field(&s_note_field, r.note);
    s_edit_w[14].flags = have ? 0 : UI_F_HIDDEN;
    s_edit_form.focus = ID_AMT;
    ui_form_draw(&s_edit_form);
}

/* Saves the form. False (and the form stays) if the amount cannot be read. */
static bool edit_ok(bool quiet)
{
    bool blank = strspn(s_amt, " ") == strlen(s_amt) && !s_vend[0] && !s_note[0];
    if (blank && s_cur < 0) {
        show_list(-1); /* nothing written: no expense */
        return true;
    }
    exp_rec_t r;
    memset(&r, 0, sizeof(r));
    if (!exp_parse_amount(s_amt, &r.cents)) {
        if (!quiet) {
            ui_alert(UI_ALERT_WARNING, "Expenses", "Enter the amount as a number, like 12.50.",
                     "OK");
            ui_form_set_focus(&s_edit_form, ID_AMT);
        }
        return false;
    }
    r.date = s_edit_date;
    snprintf(r.category, sizeof(r.category), "%s", s_cat);
    snprintf(r.payment, sizeof(r.payment), "%s", s_pay);
    snprintf(r.vendor, sizeof(r.vendor), "%s", s_vend);
    snprintf(r.note, sizeof(r.note), "%s", s_note);
    for (char *p = r.note; *p; p++) {
        if (*p == '\n') {
            *p = ' '; /* one line in the file */
        }
    }
    int at = exp_db_put(s_cur, &r);
    if (at < 0) {
        ui_alert(UI_ALERT_ERROR, "Expenses", "The list is full. Export and delete old expenses.",
                 "OK");
        show_list(-1);
        return true;
    }
    if (s_cat_list.sel >= 0) {
        s_last_cat = s_cat_list.sel;
    }
    if (s_pay_list.sel >= 0) {
        s_last_pay = s_pay_list.sel;
    }
    save();
    /* Show the period that holds the expense, if the one shown does not. */
    int32_t from, to;
    period(s_show_list.sel, &from, &to);
    if (r.date < from || r.date > to) {
        int y0, m0, d0, y1, m1, d1;
        dt_civil_from_days(today(), &y0, &m0, &d0);
        dt_civil_from_days(r.date, &y1, &m1, &d1);
        s_show_list.sel = (int16_t)(y1 == y0 && m1 == m0 ? SHOW_MONTH
                                    : y1 == y0           ? SHOW_YEAR
                                                         : SHOW_ALL);
    }
    show_list(at);
    return true;
}

static void edit_delete(void)
{
    if (s_cur < 0) {
        show_list(-1);
        return;
    }
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Expense", "Delete this expense?", "OK|Cancel") != 0) {
        return;
    }
    exp_db_remove(s_cur);
    save();
    show_list(-1);
}

static void new_expense(void)
{
    if (exp_db_writable()) {
        show_edit(-1);
    }
}

/* ---- App ------------------------------------------------------------------------------- */

/* A scanned code for Expenses (docs/qr.md): one row of expenses.csv. */
static bool expense_qr_store(const char *body, int len)
{
    exp_rec_t r;
    if (!exp_db_parse_row(body, len, &r)) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "The expense could not be read.", "OK");
        return false;
    }
    if (!exp_db_init() || (exp_db_load(), !exp_db_writable())) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "expenses.csv cannot be changed right now.",
                 "OK");
        return false;
    }
    if (exp_db_put(-1, &r) < 0 || exp_db_save() < 0) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "The expense could not be saved.", "OK");
        return false;
    }
    return true;
}

void expense_qr_setup(void)
{
    qr_act_register("expense", &expense_app, expense_qr_store);
}

static void expense_start(void)
{
    s_amt_field.numeric = hal_keypad() == HAL_KEYPAD_PHONE; /* its keys type digits, then */
    s_map = os_app_alloc(EXP_MAX * sizeof(int16_t));
    s_t = os_app_alloc(sizeof(*s_t));
    s_list_w = os_app_alloc(sizeof(s_list_w0));
    s_edit_w = os_app_alloc(sizeof(s_edit_w0));
    s_form = &s_list_form;
    if (!s_map || !s_t || !s_list_w || !s_edit_w || !exp_db_init()) {
        ui_alert(UI_ALERT_ERROR, "Expenses", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    memcpy(s_list_w, s_list_w0, sizeof(s_list_w0));
    memcpy(s_edit_w, s_edit_w0, sizeof(s_edit_w0));
    ui_form_set_widgets(&s_list_form, s_list_w);
    ui_form_set_widgets(&s_edit_form, s_edit_w);
    memset(s_t, 0, sizeof(*s_t));
    s_amt_field.buf = s_amt;
    s_vend_field.buf = s_vend;
    s_note_field.buf = s_note;
    s_edit_w[1].text = s_date_text;
    s_edit_w[5].text = s_cat;
    s_edit_w[7].text = s_pay;
    s_cat_list.items = exp_categories;
    s_cat_list.count = (int16_t)exp_category_count;
    s_pay_list.items = exp_payments;
    s_pay_list.count = (int16_t)exp_payment_count;
    exp_db_load();
    s_table.top = 0;
    show_list(-1);
    if (!exp_db_writable()) {
        ui_alert(UI_ALERT_WARNING, "Expenses",
                 "expenses.csv could not be read. The list is read-only until the file is fixed.",
                 "OK");
    }
}

static void expense_stop(void)
{
    /* An open form is kept, like OK, if its amount can be read. */
    if (s_t && s_form == &s_edit_form && exp_db_writable()) {
        edit_ok(true);
    }
}

static void expense_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(s_form);
        ui_form_sync_scrollbars(s_form);
        return;
    }
    if (ui_form_handle(s_form, e)) {
        return;
    }
    if (e->type == EVT_MENU) {
        switch (e->ctl.id) {
        case CMD_NEW:
            new_expense();
            break;
        case CMD_EXPORT:
            export_period();
            break;
        case CMD_DELETE:
            edit_delete();
            break;
        case CMD_ABOUT:
            ui_alert(UI_ALERT_INFO, "Expenses",
                     "Expenses are kept in PDA/expenses.csv on the card, which a spreadsheet can "
                     "open.",
                     "OK");
            break;
        }
        return;
    }
    if (s_form == &s_list_form) {
        if (e->type == EVT_TBL_SELECT && e->ctl.value >= 0 && e->ctl.value < s_rows) {
            if (exp_db_writable()) {
                show_edit(s_map[e->ctl.value]);
            }
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_NEW) {
            new_expense();
        } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_SHOW) {
            s_table.top = 0;
            show_list(-1);
        } else if (e->type == EVT_CHAR && e->key.code >= ' ' && exp_db_writable()) {
            new_expense(); /* writing on the list starts a new expense */
            ui_field_insert(&s_edit_form, ID_AMT, e->key.code);
        } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
            list_page(e->key.code == KEY_UP ? -1 : 1);
        }
        return;
    }
    if (e->type == EVT_CTL_SELECT) {
        switch (e->ctl.id) {
        case ID_OK:
            edit_ok(false);
            break;
        case ID_CANCEL:
            show_list(s_cur);
            break;
        case ID_DEL:
            edit_delete();
            break;
        case ID_DATE: {
            int y, m, d;
            dt_civil_from_days(s_edit_date, &y, &m, &d);
            if (ui_pick_date("Expense Date", &y, &m, &d)) {
                s_edit_date = dt_days_from_civil(y, m, d);
                set_date_text();
            }
            ui_form_draw(&s_edit_form);
            break;
        }
        }
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_CAT) {
        snprintf(s_cat, sizeof(s_cat), "%s", exp_categories[e->ctl.value]);
        show_choices();
        ui_form_draw_widget(&s_edit_form, ID_CAT);
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_PAY) {
        snprintf(s_pay, sizeof(s_pay), "%s", exp_payments[e->ctl.value]);
        show_choices();
        ui_form_draw_widget(&s_edit_form, ID_PAY);
    }
}

const os_app_t expense_app = {
    .name = "expense",
    .title = "Expenses",
    .start = expense_start,
    .handle = expense_handle,
    .stop = expense_stop,
    .draw_icon = icon_expense,
    .flags = OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_ORGANIZER,
};
