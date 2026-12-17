/*
 * todo — To Do List. A table of items (check box, priority, description, due date) and
 * an item form for editing.
 *
 * Tap a check box to complete an item; tap anywhere else on a row to edit it. New opens
 * a blank item. Every change is saved at once (the file is small). Items past their due
 * date show "!" after the date. Due dates come from presets or the date picker. Ticking a
 * repeating item off leaves the ticked copy and moves the item to its next date; clearing
 * that check box at once takes it back.
 */
#include "apps/todo/todo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "apps/icons.h"
#include "apps/todo/todo_db.h"
#include "apps/trash/trash.h"
#include "hal.h"
#include "os/open.h"
#include "os/dt.h"
#include "os/tz.h"
#include "os/beam.h"
#include "os/qr_act.h"
#include "os/find.h"
#include "os/priv.h"
#include "os/screenpic.h"
#include "os/tr.h"
#include "ui/form.h"
#include "ui/pick.h"
#include "pda.h"

#define TAG "todo"

enum { CMD_NEW = 1, CMD_PURGE, CMD_DELETE, CMD_BEAM, CMD_ABOUT };

/* ---- List view ------------------------------------------------------------------------- */

enum { ID_TABLE = 1, ID_TABLE_SCROLL, ID_NEW, ID_RO };

#define ROW_H     16
#define LIST_Y    20
#define LIST_ROWS 12
#define COL_CHECK 0
#define COL_PRIO  1
#define COL_TEXT  2
#define COL_DUE   3

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);

static uint8_t s_cols[] = {17, 13, 0, 42}; /* the text column takes the rest */
static ui_table_t s_table = {0, 4, 0, -1, ROW_H, s_cols, list_cell, NULL, ID_TABLE_SCROLL};
static ui_scroll_t s_table_scroll;

static ui_widget_t s_list_w[] = {
    {ID_TABLE, UI_TABLE, UI_F_HOLD, {0, LIST_Y, 228, LIST_ROWS * ROW_H}, NULL, NULL, 0, &s_table, UI_A_WIDE | UI_A_TALL},
    {ID_TABLE_SCROLL,
     UI_SCROLL,
     0,
     {230, LIST_Y, 10, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_table_scroll, UI_A_RIGHT | UI_A_TALL},
    {ID_NEW, UI_BUTTON, 0, {4, 220, 40, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_RO,
     UI_LABEL,
     UI_F_RIGHT | UI_F_HIDDEN,
     {60, 224, 176, 11},
     "File damaged: read-only",
     &ui_font_small,
     0,
     NULL, UI_A_BOTTOM | UI_A_WIDE},
};

static const ui_menu_item_t s_rec_items[] = {
    {CMD_NEW, "New To Do", 'N'},
    {CMD_PURGE, "Delete Completed...", 'E'},
};
static const ui_menu_item_t s_opt_items[] = {{CMD_ABOUT, "About To Do List", 0}};
static const ui_menu_t s_list_menus[] = {{"Record", s_rec_items, 2}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_list_menubar = {s_list_menus, 2};

static void list_draw(ui_form_t *f);

static ui_form_t s_list_form = {
    .title = "To Do List",
    .widgets = s_list_w,
    .count = 4,
    .menu = &s_list_menubar,
    .draw = list_draw,
};

/* ---- Item view ------------------------------------------------------------------------- */

enum {
    ID_DESC_LABEL = 1,
    ID_DESC,
    ID_PRIO_LABEL,
    ID_P1,
    ID_P2,
    ID_P3,
    ID_P4,
    ID_P5,
    ID_DUE_LABEL,
    ID_DUE,
    ID_OK,
    ID_CANCEL,
    ID_DEL,
    ID_PRIV,
    ID_REP_LABEL,
    ID_REP,
    ID_WITH_LABEL,
    ID_WITH,
};

static char s_desc[TODO_TEXT_MAX];
static ui_field_t s_desc_field = {s_desc, sizeof(s_desc), 0, 0, 0, true, true, 0};

static const char *const s_due_items[] = {"No Date", "Today", "Tomorrow", "One Week Later",
                                          "Choose Date..."};
static ui_list_t s_due_list = {s_due_items, 5, 0, 0, NULL};
static char s_due_text[20];

static const char *const s_rep_items[] = {"Never",       "Every day",  "Every week",
                                          "Every month", "Every year", "Other..."};
static ui_list_t s_rep_list = {s_rep_items, 6, 0, 0, NULL};
static char s_rep_text[40];
static char s_who[PERSON_TEXT + 1]; /* the person it is with (people.h) */
static char s_who_text[40];

static ui_widget_t s_item_w[] = {
    {ID_DESC_LABEL, UI_LABEL, 0, {4, 22, 100, 16}, "Description:", &ui_font_bold, 0, NULL},
    {ID_DESC, UI_FIELD, 0, {4, 40, 232, 48}, NULL, NULL, 0, &s_desc_field, UI_A_WIDE},
    {ID_PRIO_LABEL, UI_LABEL, UI_F_RIGHT, {4, 100, 70, 18}, "Priority:", &ui_font_bold, 0, NULL},
    {ID_P1, UI_PUSH, 0, {80, 100, 23, 18}, "1", NULL, 1, NULL},
    {ID_P2, UI_PUSH, 0, {102, 100, 23, 18}, "2", NULL, 1, NULL},
    {ID_P3, UI_PUSH, 0, {124, 100, 23, 18}, "3", NULL, 1, NULL},
    {ID_P4, UI_PUSH, 0, {146, 100, 23, 18}, "4", NULL, 1, NULL},
    {ID_P5, UI_PUSH, 0, {168, 100, 23, 18}, "5", NULL, 1, NULL},
    {ID_DUE_LABEL, UI_LABEL, UI_F_RIGHT, {4, 128, 70, 16}, "Due Date:", &ui_font_bold, 0, NULL},
    {ID_DUE, UI_POPUP, 0, {80, 128, 150, 16}, s_due_text, NULL, 0, &s_due_list, UI_A_WIDE},
    {ID_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CANCEL, UI_BUTTON, 0, {46, 220, 56, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_DEL, UI_BUTTON, 0, {108, 220, 56, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_PRIV, UI_CHECK, 0, {168, 220, 68, 18}, "Private", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_REP_LABEL, UI_LABEL, UI_F_RIGHT, {4, 150, 70, 16}, "Repeat:", &ui_font_bold, 0, NULL},
    {ID_REP, UI_POPUP, 0, {80, 150, 150, 16}, s_rep_text, NULL, 0, &s_rep_list, UI_A_WIDE},
    {ID_WITH_LABEL, UI_LABEL, UI_F_RIGHT, {4, 174, 70, 16}, "With:", &ui_font_bold, 0, NULL},
    {ID_WITH, UI_BUTTON, 0, {80, 173, 150, 18}, s_who_text, NULL, 0, NULL, UI_A_WIDE},
};

static const ui_menu_item_t s_item_rec[] = {{CMD_DELETE, "Delete Item...", 'D'},
                                            {CMD_BEAM, "Beam Item", 'B'}};
static const ui_menu_t s_item_menus[] = {{"Record", s_item_rec, 2}, {"Options", s_opt_items, 1}};
static const ui_menubar_t s_item_menubar = {s_item_menus, 2};

static ui_form_t s_item_form = {
    .title = "To Do Item",
    .widgets = s_item_w,
    .count = (int)(sizeof(s_item_w) / sizeof(s_item_w[0])),
    .menu = &s_item_menubar,
};

/* ---- State ----------------------------------------------------------------------------- */

static ui_form_t *s_form;
static int s_cur = -1;     /* item being edited; -1 = new */
static int32_t s_edit_due; /* due date in the item form */
static int s_rep_unit, s_rep_n;         /* its repeat: TODO_REP_*, every n */
static char s_rep_custom[TODO_REP_MAX]; /* or a rule only another program can edit */

static int32_t today(void)
{
    return dt_day_of(tz_now());
}

static void save(void)
{
    if (todo_db_save() < 0 && todo_db_writable()) {
        ui_alert(UI_ALERT_ERROR, "To Do List", "Changes could not be saved. Storage may be full.",
                 "OK");
    }
}

/* ---- List ------------------------------------------------------------------------------ */

/* Rows skip private items in Hide mode (os/priv.h). */
static int listed_count(void)
{
    int n = 0;
    for (int i = 0; i < todo_db_count(); i++) {
        n += priv_listed(todo_db_get(i)->priv);
    }
    return n;
}

static int row_item(int row)
{
    for (int i = 0; i < todo_db_count(); i++) {
        if (priv_listed(todo_db_get(i)->priv) && row-- == 0) {
            return i;
        }
    }
    return -1;
}

static int item_row(int item)
{
    int row = 0;
    for (int i = 0; item >= 0 && i < todo_db_count(); i++) {
        if (priv_listed(todo_db_get(i)->priv)) {
            if (i >= item) {
                return row;
            }
            row++;
        }
    }
    return -1;
}

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    const todo_t *t = todo_db_get(row_item(row));
    if (!t) {
        return;
    }
    if (priv_masked(t->priv)) {
        if (col == COL_TEXT) {
            priv_draw_mask(r);
        }
        return;
    }
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const ui_font_t *f = ui_font_body();
    int ty = ui_text_center_y(f, r.y, r.h);
    char s[16];
    switch (col) {
    case COL_CHECK: {
        int bx = r.x + 4, by = r.y + (r.h - 10) / 2;
        ui_fb_rect(bx, by, 10, 10, ui_role(UI_ROLE_FRAME));
        if (t->done) {
            ui_draw_check(bx + 1, by + 1, ui_role(UI_ROLE_ACCENT));
        }
        break;
    }
    case COL_PRIO:
        snprintf(s, sizeof(s), "%d", t->priority);
        ui_text_draw(f, r.x + 2, ty, s, fg);
        break;
    case COL_TEXT:
        ui_text_draw_trunc(f, r.x + 2, ty, t->text, r.w - 4, fg);
        break;
    case COL_DUE:
        if (t->due != TODO_NO_DUE) {
            int y, m, d;
            dt_civil_from_days(t->due, &y, &m, &d);
            bool late = !t->done && t->due < today();
            snprintf(s, sizeof(s), "%d/%d%s", m, d, late ? "!" : "");
            ui_text_draw(&ui_font_small, r.x + r.w - 2 - ui_text_width(&ui_font_small, s),
                         ui_text_center_y(&ui_font_small, r.y, r.h), s, fg);
        } else {
            ui_text_draw(&ui_font_small, r.x + r.w - 10, ui_text_center_y(&ui_font_small, r.y, r.h),
                         "-", fg);
        }
        break;
    }
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    if (listed_count() == 0) {
        bool rw = todo_db_writable();
        ui_draw_text_centered(&ui_font_std, ui_anchor_rect(ui_rect(0, 100, 240, 16), UI_A_WIDE | UI_A_VCENTER),
                              rw ? "Nothing to do." : "No items could be read.",
                              ui_role(UI_ROLE_TEXT));
        ui_draw_text_centered(&ui_font_small, ui_anchor_rect(ui_rect(0, 120, 240, 11), UI_A_WIDE | UI_A_VCENTER),
                              rw ? "Tap New to add an item." : "Fix data/todo.json on a computer.",
                              ui_role(UI_ROLE_TEXT));
    }
}


/* Rows that show (fewer with Large text, more on a taller screen). */
static int list_rows(void)
{
    int n = ui_table_visible_rows(ui_form_get(&s_list_form, ID_TABLE));
    return n > 0 ? n : 1;
}

static void show_list(int select)
{
    s_form = &s_list_form;
    s_table.row_h = (uint8_t)ui_font_body()->line_height; /* taller with Large text */
    s_cols[COL_PRIO] = (uint8_t)(ui_text_large() ? 17 : 13); /* room for a large digit */
    select = item_row(select);
    s_table.rows = (int16_t)listed_count();
    s_table.sel = -1;
    if (select >= 0 && (select < s_table.top || select >= s_table.top + list_rows())) {
        s_table.top = (int16_t)(select - list_rows() / 2);
    }
    int max_top = s_table.rows - list_rows();
    if (s_table.top > max_top) {
        s_table.top = (int16_t)max_top;
    }
    if (s_table.top < 0) {
        s_table.top = 0;
    }
    s_list_w[3].flags = todo_db_writable() ? (UI_F_RIGHT | UI_F_HIDDEN) : UI_F_RIGHT;
    s_list_w[2].flags = todo_db_writable() ? 0 : UI_F_DISABLED;
    ui_form_draw(&s_list_form);
    ui_form_sync_scrollbars(&s_list_form);
}

static void list_page(int dir)
{
    int max_top = s_table.rows - list_rows();
    int top = s_table.top + dir * (list_rows() - 1);
    top = top > max_top ? max_top : top;
    top = top < 0 ? 0 : top;
    if (top != s_table.top) {
        s_table.top = (int16_t)top;
        ui_form_draw_widget(&s_list_form, ID_TABLE);
        ui_form_sync_scrollbars(&s_list_form);
    }
}

/* ---- Item ------------------------------------------------------------------------------ */

static void set_due_text(void)
{
    if (s_edit_due == TODO_NO_DUE) {
        snprintf(s_due_text, sizeof(s_due_text), "%s", tr("No Date"));
    } else {
        int y, m, d;
        dt_civil_from_days(s_edit_due, &y, &m, &d);
        dt_format_date_wday(y, m, d, s_due_text, sizeof(s_due_text));
    }
    s_item_w[9].text = s_due_text;
}

/* The rule as the form has it, for its due date. */
static void edit_repeat(char *out, int cap)
{
    if (s_rep_custom[0]) {
        snprintf(out, (size_t)cap, "%s", s_rep_custom);
    } else {
        todo_rep_make(s_rep_unit, s_rep_n, s_edit_due, out, cap);
    }
}

static void set_rep_text(void)
{
    char rule[TODO_REP_MAX];
    edit_repeat(rule, sizeof(rule));
    todo_rep_text(rule, s_rep_text, sizeof(s_rep_text));
    s_item_w[15].text = s_rep_text; /* choosing from the popup puts the choice there */
    s_rep_list.sel = (int16_t)(s_rep_custom[0] ? -1 : s_rep_unit && s_rep_n > 1 ? 5 : s_rep_unit);
}

/* "Every [3] days" ... False: cancelled. */
static bool ask_repeat(void)
{
    enum { R_EVERY = 1, R_N, R_DAY, R_WEEK, R_MONTH, R_YEAR, R_NOTE, R_OK, R_CANCEL };
    ui_range_t n = {.min = 1, .max = 99, .value = (int16_t)(s_rep_unit ? s_rep_n : 3), .step = 1};
    int unit = s_rep_unit ? s_rep_unit : TODO_REP_DAY;
    ui_widget_t w[] = {
        {R_EVERY, UI_LABEL, 0, {14, 41, 40, 16}, "Every", &ui_font_bold, 0, NULL},
        {R_N, UI_STEPPER, 0, {60, 40, 60, 18}, NULL, NULL, 0, &n},
        {R_DAY, UI_PUSH, 0, {14, 70, 50, 18}, "Days", NULL, 1, NULL},
        {R_WEEK, UI_PUSH, 0, {63, 70, 54, 18}, "Weeks", NULL, 1, NULL},
        {R_MONTH, UI_PUSH, 0, {116, 70, 56, 18}, "Months", NULL, 1, NULL},
        {R_YEAR, UI_PUSH, 0, {171, 70, 50, 18}, "Years", NULL, 1, NULL},
        {R_NOTE, UI_LABEL, 0, {14, 100, 212, 50},
         "Days count from the day you tick it off. Weeks, months and years keep their own day, "
         "even if you are late.",
         &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
        {R_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
        {R_CANCEL, UI_BUTTON, 0, {46, 220, 56, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    };
    w[1 + unit].flags = UI_F_ON;
    ui_form_t f = {.title = "Repeat", .widgets = w, .count = (int)(sizeof(w) / sizeof(w[0])), .track = -1};
    ui_form_draw(&f);
    bool ok = false;
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
        } else if (ui_form_handle(&f, &e)) {
            continue;
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == R_OK) {
            for (int u = TODO_REP_DAY; u <= TODO_REP_YEAR; u++) {
                unit = w[1 + u].flags & UI_F_ON ? u : unit;
            }
            s_rep_unit = unit;
            s_rep_n = n.value;
            s_rep_custom[0] = '\0';
            ok = true;
            break;
        } else if ((e.type == EVT_CTL_SELECT && e.ctl.id == R_CANCEL) ||
                   (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        }
    }
    ui_form_closed(&f);
    return ok;
}

/* A private item sealed with a key not here (os/seal.h): says so. */
static bool shut_says(const todo_t *t)
{
    if (!t || !t->shut) {
        return false;
    }
    ui_alert(UI_ALERT_INFO, "To Do", "This private item is encrypted, and the key to open it is not here.", "OK");
    return true;
}

static void show_item(int index)
{
    const todo_t *t = index >= 0 ? todo_db_get(index) : NULL;
    if (shut_says(t)) {
        ui_form_draw(&s_list_form);
        return;
    }
    s_cur = t ? index : -1;
    if (t && t->priv) {
        screenpic_secret();
    }
    s_form = &s_item_form;
    snprintf(s_desc, sizeof(s_desc), "%s", t ? t->text : "");
    s_desc_field.len = (uint16_t)strlen(s_desc);
    s_desc_field.cursor = s_desc_field.len;
    s_desc_field.top = 0;
    int prio = t ? t->priority : 1;
    for (int p = 1; p <= 5; p++) {
        s_item_w[2 + p].flags = p == prio ? UI_F_ON : 0;
    }
    s_edit_due = t ? t->due : TODO_NO_DUE;
    set_due_text();
    s_rep_custom[0] = '\0';
    if (!todo_rep_read(t ? t->repeat : "", &s_rep_unit, &s_rep_n)) {
        snprintf(s_rep_custom, sizeof(s_rep_custom), "%s", t->repeat);
    }
    set_rep_text();
    snprintf(s_who, sizeof(s_who), "%s", t ? t->who : "");
    people_label(s_who, s_who_text, sizeof(s_who_text));
    s_item_w[12].flags = t ? 0 : UI_F_HIDDEN; /* nothing to delete yet */
    s_item_w[13].flags = t && t->priv ? UI_F_ON : 0;
    s_item_form.focus = ID_DESC;
    ui_form_draw(&s_item_form);
}

static int edit_priority(void)
{
    for (int p = 1; p <= 5; p++) {
        if (s_item_w[2 + p].flags & UI_F_ON) {
            return p;
        }
    }
    return 1;
}

static void item_ok(void)
{
    int at = s_cur;
    bool blank = strspn(s_desc, " \n") == strlen(s_desc);
    if (blank) {
        /* An emptied item is removed, a blank new one never added. */
        if (s_cur >= 0) {
            todo_db_remove(s_cur);
            save();
        }
        show_list(at);
        return;
    }
    todo_t t;
    memset(&t, 0, sizeof(t));
    if (s_cur >= 0) {
        t = *todo_db_get(s_cur);
    }
    snprintf(t.text, sizeof(t.text), "%s", s_desc);
    for (char *p = t.text; *p; p++) {
        if (*p == '\n') {
            *p = ' '; /* descriptions are one line in the file and the list */
        }
    }
    t.priority = (uint8_t)edit_priority();
    t.due = s_edit_due;
    edit_repeat(t.repeat, sizeof(t.repeat));
    memcpy(t.who, s_who, sizeof(t.who));
    t.priv = (s_item_w[13].flags & UI_F_ON) != 0;
    if (s_cur >= 0) {
        *todo_db_get(s_cur) = t;
        at = todo_db_resort(s_cur);
    } else {
        at = todo_db_add(&t);
        if (at < 0) {
            ui_alert(UI_ALERT_ERROR, "To Do List", "The list is full.", "OK");
            show_list(-1);
            return;
        }
    }
    save();
    show_list(at);
}

static void item_delete(void)
{
    if (s_cur < 0) {
        show_list(-1);
        return;
    }
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Item", "Delete this to do item?", "OK|Cancel") != 0) {
        return;
    }
    if (!trash_todo(s_cur) && !trash_gone_for_good()) {
        return;
    }
    int at = s_cur;
    todo_db_remove(s_cur);
    save();
    show_list(at < todo_db_count() ? at : todo_db_count() - 1);
}

static void new_item(void)
{
    if (!todo_db_writable()) {
        return;
    }
    show_item(-1);
}

/* ---- Beaming --------------------------------------------------------------------------- */

static int s_open = -1; /* an item just beamed here: select it at start */

static int fill_item(char *out, int cap, void *ctx)
{
    return todo_db_format(ctx, out, cap);
}

/* Beams the item as it stands in the form (saved or not). */
static void beam_item(void)
{
    if (s_form != &s_item_form) {
        return;
    }
    todo_t t;
    memset(&t, 0, sizeof(t));
    if (s_cur >= 0) {
        t = *todo_db_get(s_cur);
    }
    snprintf(t.text, sizeof(t.text), "%s", s_desc);
    for (char *p = t.text; *p; p++) {
        if (*p == '\n') {
            *p = ' ';
        }
    }
    if (strspn(t.text, " ") == strlen(t.text)) {
        ui_alert(UI_ALERT_INFO, "Beam Item", "Write the item first.", "OK");
        return;
    }
    t.priority = (uint8_t)edit_priority();
    t.due = s_edit_due;
    edit_repeat(t.repeat, sizeof(t.repeat));
    memcpy(t.who, s_who, sizeof(t.who));
    beam_send_fill(BEAM_TODO, t.text, fill_item, &t);
}

/* Holding an item's row in the list: Beam or Delete it without opening it. */
static void row_menu(int row)
{
    static const char *const items[] = {"Beam Item", "Delete Item..."};
    int item = row_item(row);
    todo_t *t = todo_db_get(item);
    if (!t || (priv_masked(t->priv) && !priv_unlock()) || shut_says(t)) {
        ui_form_draw(&s_list_form);
        return;
    }
    int c = ui_table_row_menu(&s_list_form, ID_TABLE, row, items, todo_db_writable() ? 2 : 1);
    if (c == 0) {
        todo_t copy = *t;
        beam_send_fill(BEAM_TODO, copy.text, fill_item, &copy);
    } else if (c == 1) {
        s_cur = item;
        item_delete();
    }
}

/* An item beamed here (beam.h): added to the list, selected when To Do starts. */
static bool todo_receive(const char *body, int len)
{
    todo_t t;
    if (!todo_db_parse(body, len, &t)) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "The item could not be read.", "OK");
        return false;
    }
    if (!todo_db_init() || (todo_db_load(), !todo_db_writable())) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "todo.json cannot be changed right now.", "OK");
        return false;
    }
    int at = todo_db_add(&t);
    if (at < 0 || todo_db_save() < 0) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "The item could not be saved. The list may be full.",
                 "OK");
        return false;
    }
    s_open = at;
    return true;
}

/* An iCalendar property's value (unfolded lines are not needed for these short ones). */
static bool ics_prop(const char *s, int n, const char *name, char *out, int cap)
{
    int l = (int)strlen(name);
    for (int i = 0; i < n; i++) {
        if ((i == 0 || s[i - 1] == '\n') && i + l < n && !strncasecmp(s + i, name, (size_t)l) &&
            (s[i + l] == ':' || s[i + l] == ';')) {
            const char *v = memchr(s + i, ':', (size_t)(n - i));
            if (!v) {
                return false;
            }
            v++;
            int k = 0;
            while (v < s + n && *v != '\r' && *v != '\n' && k < cap - 1) {
                if (*v == '\\' && v + 1 < s + n && v[1] != '\r' && v[1] != '\n') {
                    v++;
                    out[k++] = *v == 'n' || *v == 'N' ? ' ' : *v;
                    v++;
                    continue;
                }
                out[k++] = *v++;
            }
            out[k] = '\0';
            return true;
        }
    }
    return false;
}

static bool add_item(const todo_t *t)
{
    return todo_db_add(t) >= 0;
}

/* A scanned code for To Do (docs/qr.md): one item as JSON (as beamed), an iCalendar
 * VTODO, or plain text, one item per line. */
static bool todo_qr_store(const char *body, int len)
{
    int i = 0;
    while (i < len && (body[i] == ' ' || body[i] == '\r' || body[i] == '\n')) {
        i++;
    }
    if (i < len && body[i] == '{') {
        return todo_receive(body + i, len - i);
    }
    if (!todo_db_init() || (todo_db_load(), !todo_db_writable())) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(), "todo.json cannot be changed right now.", "OK");
        return false;
    }
    todo_t t;
    int added = 0, first = -1;
    bool ok = true;
    if (len - i > 6 && !strncasecmp(body + i, "BEGIN:", 6)) {
        memset(&t, 0, sizeof(t));
        t.priority = 3;
        t.due = TODO_NO_DUE;
        char v[TODO_TEXT_MAX];
        if (!ics_prop(body, len, "SUMMARY", t.text, sizeof(t.text)) || !t.text[0]) {
            ui_alert(UI_ALERT_ERROR, beam_alert_title(), "The item could not be read.", "OK");
            return false;
        }
        int y, m, d;
        if (ics_prop(body, len, "DUE", v, sizeof(v)) && sscanf(v, "%4d%2d%2d", &y, &m, &d) == 3 &&
            m >= 1 && m <= 12 && d >= 1 && d <= 31) {
            t.due = dt_days_from_civil(y, m, d);
        }
        if (ics_prop(body, len, "PRIORITY", v, sizeof(v))) {
            int p = atoi(v); /* iCalendar 1 (high) .. 9 (low), 0 = none */
            t.priority = p <= 0 ? 3 : (uint8_t)((p + 1) / 2 > 5 ? 5 : (p + 1) / 2);
        }
        char rule[TODO_REP_MAX + 1];
        if (ics_prop(body, len, "RRULE", rule, sizeof(rule)) && strlen(rule) < TODO_REP_MAX) {
            memcpy(t.repeat, rule, strlen(rule) + 1);
        }
        t.done = ics_prop(body, len, "STATUS", v, sizeof(v)) && !strcasecmp(v, "COMPLETED");
        first = todo_db_add(&t);
        ok = first >= 0;
        added = ok;
    } else {
        while (i < len && ok) {
            int e = i;
            while (e < len && body[e] != '\n') {
                e++;
            }
            int l = e - i;
            while (l > 0 && (body[i + l - 1] == '\r' || body[i + l - 1] == ' ')) {
                l--;
            }
            if (l > 0) {
                memset(&t, 0, sizeof(t));
                t.priority = 3;
                t.due = TODO_NO_DUE;
                snprintf(t.text, sizeof(t.text), "%.*s", l, body + i);
                ok = add_item(&t);
                added += ok;
            }
            i = e + 1;
        }
    }
    if (!added || !ok || todo_db_save() < 0) {
        ui_alert(UI_ALERT_ERROR, beam_alert_title(),
                 "The items could not be saved. The list may be full.", "OK");
        return false;
    }
    s_open = first >= 0 ? first : -1;
    return true;
}

void todo_beam_setup(void)
{
    beam_register(BEAM_TODO, &todo_app, todo_receive);
    qr_act_register("todo", &todo_app, todo_qr_store); /* docs/qr.md */
}

/* ---- App ------------------------------------------------------------------------------- */

/* ---- Find ---- */

static void todo_search(const char *text, find_hit_fn hit, void *ctx)
{
    if (!todo_db_init() || todo_db_load() < 0) {
        return;
    }
    for (int i = 0; i < todo_db_count(); i++) {
        if (priv_findable(todo_db_get(i)->priv) && find_match(todo_db_get(i)->text, text) &&
            !hit(ctx, todo_db_get(i)->text, i)) {
            return;
        }
    }
}

static int s_find_open = -1; /* an item picked in Find: open it at start */

static void todo_find_open(int ref)
{
    s_find_open = ref;
}

void todo_find_setup(void)
{
    static const find_source_t src = {"To Do List", &todo_app, todo_search, todo_find_open};
    find_register(&src);
}

static void todo_start(void)
{
    if (!todo_db_init()) {
        ui_alert(UI_ALERT_ERROR, "To Do List", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    todo_db_load();
    if (todo_db_roll(today()) > 0) { /* ticked by a program that knows no repeats */
        save();
        s_open = -1;
    }
    s_table.top = 0;
    int pick = s_find_open;
    s_find_open = -1;
    show_list(pick >= 0 ? pick : s_open);
    s_open = -1;
    if (pick >= 0 && pick < todo_db_count()) {
        show_item(pick);
    }
    open_kind_t kind;
    const char *sent = open_take(&todo_app, &kind); /* text sent here: a new item */
    if (sent && kind == OPEN_TEXT && todo_db_writable()) {
        show_item(-1);
        snprintf(s_desc, sizeof(s_desc), "%s", sent);
        s_desc_field.len = (uint16_t)strlen(s_desc);
        s_desc_field.cursor = s_desc_field.len;
        ui_form_draw(s_form);
    }
    if (!todo_db_writable()) {
        ui_alert(UI_ALERT_WARNING, "To Do List",
                 "todo.json could not be read. The list is read-only until the file is fixed.",
                 "OK");
    }
}

static void todo_handle(const evt_t *e)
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
            new_item();
            break;
        case CMD_DELETE:
            item_delete();
            break;
        case CMD_BEAM:
            beam_item();
            break;
        case CMD_PURGE:
            if (todo_db_writable() &&
                ui_alert(UI_ALERT_CONFIRM, "Delete Completed", "Delete all completed items?",
                         "OK|Cancel") == 0 &&
                (trash_todos_done() || trash_gone_for_good()) && todo_db_purge_done() > 0) {
                save();
                show_list(-1);
            }
            break;
        case CMD_ABOUT:
            ui_alert(UI_ALERT_INFO, "To Do List", "Items are kept in data/todo.json.", "OK");
            break;
        }
        return;
    }
    if (s_form == &s_list_form) {
        if (e->type == EVT_TBL_SELECT) {
            int item = row_item(e->ctl.value);
            todo_t *t = todo_db_get(item);
            if (t && priv_masked(t->priv)) {
                if (todo_db_writable() && priv_unlock()) {
                    show_item(item);
                } else {
                    s_table.sel = -1;
                    ui_form_draw(&s_list_form);
                }
            } else if (t && e->ctl.col == COL_CHECK && todo_db_writable() && shut_says(t)) {
                ui_form_draw(&s_list_form);
            } else if (t && e->ctl.col == COL_CHECK && todo_db_writable()) {
                bool moves = !t->done && t->repeat[0];
                int at = t->done ? todo_db_untick(item) : -1;
                if (moves) {
                    at = todo_db_tick(item, today());
                } else if (at < 0) {
                    t->done = !t->done;
                }
                save();
                if (at >= 0) {
                    show_list(at); /* the rows have moved */
                } else {
                    ui_form_draw_widget(&s_list_form, ID_TABLE);
                }
            } else if (t && todo_db_writable()) {
                show_item(item);
            }
        } else if (e->type == EVT_ROW_HOLD) {
            row_menu(e->ctl.value);
        } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_NEW) {
            new_item();
        } else if (e->type == EVT_CHAR && e->key.code >= ' ' && todo_db_writable()) {
            new_item(); /* writing on the list starts a new item */
            ui_field_insert(&s_item_form, ID_DESC, e->key.code);
        } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
            list_page(e->key.code == KEY_UP ? -1 : 1);
        }
    } else {
        if (e->type == EVT_CTL_SELECT) {
            switch (e->ctl.id) {
            case ID_OK:
                item_ok();
                break;
            case ID_CANCEL:
                show_list(s_cur);
                break;
            case ID_DEL:
                item_delete();
                break;
            case ID_WITH:
                if (people_edit(s_who, sizeof(s_who), 1)) {
                    people_label(s_who, s_who_text, sizeof(s_who_text));
                }
                ui_form_draw(&s_item_form);
                break;
            }
        } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_DUE) {
            static const int8_t offset[] = {0, 0, 1, 7};
            if (e->ctl.value == 4) {
                int y, m, d;
                dt_civil_from_days(s_edit_due == TODO_NO_DUE ? today() : s_edit_due, &y, &m, &d);
                if (!ui_pick_date("Due Date", &y, &m, &d)) {
                    return;
                }
                s_edit_due = dt_days_from_civil(y, m, d);
            } else {
                s_edit_due = e->ctl.value == 0 ? TODO_NO_DUE : today() + offset[e->ctl.value];
                if (e->ctl.value == 0) {
                    s_rep_unit = TODO_REP_NONE; /* nothing to count from */
                    s_rep_custom[0] = '\0';
                }
            }
            set_due_text();
            set_rep_text();
            ui_form_draw_widget(&s_item_form, ID_DUE);
            ui_form_draw_widget(&s_item_form, ID_REP);
        } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_REP) {
            if (e->ctl.value == 5) {
                ask_repeat();
            } else {
                s_rep_unit = e->ctl.value;
                s_rep_n = 1;
                s_rep_custom[0] = '\0';
            }
            if (s_rep_unit && s_edit_due == TODO_NO_DUE) {
                s_edit_due = today();
                set_due_text();
            }
            set_rep_text();
            ui_form_draw(&s_item_form);
        }
    }
}

static void todo_stop(void)
{
    /* List changes are saved as they are made; an open item form is kept, like OK. */
    if (s_form == &s_item_form && todo_db_writable()) {
        item_ok();
    }
}

const os_app_t todo_app = {
    .name = "todo",
    .title = "To Do List",
    .label = "To Do",
    .start = todo_start,
    .handle = todo_handle,
    .stop = todo_stop,
    .draw_icon = icon_todo,
    .flags = OS_APP_NEEDS_CARD | OS_APP_RECEIVES,
    .categories = PDA_CAT_ORGANIZER,
};
