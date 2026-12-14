/*
 * trash_app.c — Trash: what was deleted in the last 30 days (trash.h), newest first. Tap a
 * row to put it back or delete it for good (hold it for the same as a menu); Put Back All and
 * Empty Trash are for all of it. Private records follow Security: masked until the password,
 * or not listed (then All leaves them alone too).
 */
#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/trash/trash.h"
#include "hal.h"
#include "os/dt.h"
#include "os/priv.h"
#include "os/tz.h"
#include "pda.h"
#include "os/tr.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

enum { ID_TABLE = 1, ID_SCROLL, ID_EMPTY, ID_TOTAL };
enum { CMD_ALL_BACK = 1, CMD_EMPTY };

#define ITEMS_MAX 1000
#define TITLES    16 /* more than fit on a screen: a title is a file read */
#define LIST_Y    20
#define LIST_H    196

static void cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void list_draw(ui_form_t *f);

static trash_item_t *s_items; /* on the app heap */
static int s_n;
static struct {
    int row; /* -1 = empty */
    char text[64];
} s_title[TITLES];
static char s_total[40];

static const uint8_t s_cols[] = {0};
static ui_table_t s_table = {0, 1, 0, -1, 28, s_cols, cell, NULL, ID_SCROLL};
static ui_scroll_t s_scroll;

static ui_widget_t s_w[] = {
    {ID_TABLE, UI_TABLE, UI_F_HOLD, {0, LIST_Y, 228, LIST_H}, NULL, NULL, 0, &s_table,
     UI_A_WIDE | UI_A_TALL},
    {ID_SCROLL, UI_SCROLL, 0, {230, LIST_Y, 10, LIST_H}, NULL, NULL, 0, &s_scroll,
     UI_A_RIGHT | UI_A_TALL},
    {ID_EMPTY, UI_BUTTON, 0, {4, 220, 80, 18}, "Empty Trash", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_TOTAL, UI_LABEL, 0, {92, 222, 144, 14}, s_total, &ui_font_small, 0, NULL,
     UI_A_BOTTOM | UI_A_WIDE},
};

static const ui_menu_item_t s_menu_items[] = {{CMD_ALL_BACK, "Put Back All...", 'B'},
                                              {CMD_EMPTY, "Empty Trash...", 'E'}};
static const ui_menu_t s_menus[] = {{"Trash", s_menu_items, 2}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static ui_form_t s_form = {
    .title = "Trash",
    .widgets = s_w,
    .count = 4,
    .menu = &s_menubar,
    .draw = list_draw,
};

/* ---- The list ---- */

static const char *title_of(int row)
{
    int at = row % TITLES;
    if (s_title[at].row != row) {
        trash_title(&s_items[row], s_title[at].text, sizeof(s_title[at].text));
        s_title[at].row = row;
    }
    return s_title[at].text;
}

static void date_text(int64_t when, char *out, int cap)
{
    dt_t t;
    dt_from_secs(tz_local(when), &t);
    dt_format_date_short(t.year, t.month, t.day, out, cap);
}

static int days_left(const trash_item_t *it)
{
    int64_t left = it->when + TRASH_DAYS * 86400LL - hal_rtc_get();
    int d = left <= 0 ? 0 : (int)((left + 86399) / 86400);
    return d > TRASH_DAYS ? TRASH_DAYS : d;
}

static void cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)col;
    if (row >= s_n) {
        return;
    }
    const trash_item_t *it = &s_items[row];
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    if (priv_masked(it->priv)) {
        priv_draw_mask(ui_rect(r.x, r.y, r.w, 14));
    } else {
        ui_text_draw_trunc(&ui_font_std, r.x + 3, r.y + 1, title_of(row), r.w - 6, fg);
    }
    char date[16], line[64];
    date_text(it->when, date, sizeof(date));
    snprintf(line, sizeof(line), tr("%s, deleted %s"), tr(trash_kind_name(it->kind)), date);
    ui_text_draw(&ui_font_small, r.x + 3, r.y + 15, line, fg);
    int d = days_left(it);
    snprintf(line, sizeof(line), d == 1 ? tr("%d day left") : tr("%d days left"), d);
    ui_text_draw(&ui_font_small, r.x + r.w - 3 - ui_text_width(&ui_font_small, line), r.y + 15, line,
                 fg);
    if (!sel) {
        ui_draw_dotted_hline(r.x, r.y + r.h - 1, r.w, ui_role(UI_ROLE_TEXT));
    }
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    if (s_n == 0) {
        ui_draw_text_centered(&ui_font_std,
                              ui_anchor_rect(ui_rect(0, 92, 240, 16), UI_A_WIDE | UI_A_VCENTER),
                              "Trash is empty.", ui_role(UI_ROLE_TEXT));
        ui_draw_text_centered(&ui_font_small,
                              ui_anchor_rect(ui_rect(0, 112, 240, 12), UI_A_WIDE | UI_A_VCENTER),
                              "Deleted records stay here for 30 days.", ui_role(UI_ROLE_TEXT));
    }
}

static void load(void)
{
    s_n = s_items ? trash_scan(s_items, ITEMS_MAX) : 0;
    int n = 0;
    uint32_t bytes = 0;
    for (int i = 0; i < s_n; i++) {
        if (priv_listed(s_items[i].priv)) {
            bytes += s_items[i].size;
            s_items[n++] = s_items[i];
        }
    }
    s_n = n;
    for (int i = 0; i < TITLES; i++) {
        s_title[i].row = -1;
    }
    char size[16];
    if (bytes < 1024u * 1024u) {
        snprintf(size, sizeof(size), "%u KB", (unsigned)((bytes + 1023u) / 1024u));
    } else {
        snprintf(size, sizeof(size), "%u.%u MB", (unsigned)(bytes >> 20),
                 (unsigned)(((bytes >> 10) & 1023u) * 10u / 1024u));
    }
    s_total[0] = '\0';
    if (n) {
        snprintf(s_total, sizeof(s_total), n == 1 ? tr("%d item, %s") : tr("%d items, %s"), n, size);
    }
    ui_form_get(&s_form, ID_EMPTY)->flags = n ? 0 : UI_F_HIDDEN;
}

static void show(void)
{
    s_table.rows = (int16_t)s_n;
    s_table.sel = -1;
    int max_top = s_n - ui_table_visible_rows(ui_form_get(&s_form, ID_TABLE));
    s_table.top = (int16_t)(s_table.top > max_top ? max_top : s_table.top);
    s_table.top = (int16_t)(s_table.top < 0 ? 0 : s_table.top);
    ui_form_draw(&s_form);
    ui_form_sync_scrollbars(&s_form);
}

/* ---- What can be done ---- */

static void failed(void)
{
    ui_alert(UI_ALERT_ERROR, "Trash",
             "It could not be put back: the card may be full, or the app's file can't be changed. "
             "It is still in Trash.",
             "OK");
}

static void put_back(int row)
{
    if (trash_put_back(&s_items[row]) < 0) {
        failed();
    }
    load();
    show();
}

static void delete_one(int row)
{
    if (trash_delete(&s_items[row]) < 0) {
        ui_alert(UI_ALERT_ERROR, "Trash", "It could not be deleted.", "OK");
    }
    load();
    show();
}

static bool may_open(int row)
{
    return !priv_masked(s_items[row].priv) || priv_unlock();
}

static void open_row(int row)
{
    if (may_open(row)) {
        char msg[160], date[16];
        date_text(s_items[row].when, date, sizeof(date));
        snprintf(msg, sizeof(msg), tr("%s\n%s, deleted %s."), title_of(row),
                 trash_kind_name(s_items[row].kind), date);
        int b = ui_alert(UI_ALERT_INFO, "Trash", msg, "Put Back|Delete|Cancel");
        if (b == 0) {
            put_back(row);
            return;
        }
        if (b == 1) {
            delete_one(row);
            return;
        }
    }
    show();
}

static void all_back(void)
{
    if (s_n == 0 || ui_alert(UI_ALERT_CONFIRM, "Put Back All",
                             "Put everything in this list back where it was?", "OK|Cancel") != 0) {
        return;
    }
    int bad = 0, i = 0;
    ui_progress_open("Trash", "Putting back...");
    for (i = 0; i < s_n; i++) {
        if (!ui_progress_set(i * 100 / s_n, NULL)) {
            break;
        }
        bad += trash_put_back(&s_items[i]) < 0;
    }
    ui_progress_close();
    if (bad) {
        char msg[96];
        snprintf(msg, sizeof(msg), tr("%d of %d could not be put back. They are still in Trash."), bad, i);
        ui_alert(UI_ALERT_ERROR, "Trash", msg, "OK");
    }
    load();
    show();
}

static void empty(void)
{
    if (s_n == 0 || ui_alert(UI_ALERT_WARNING, "Empty Trash",
                             "Delete everything in this list for good? This can't be undone.",
                             "Delete|Cancel") != 0) {
        return;
    }
    for (int i = 0; i < s_n; i++) {
        if (trash_delete(&s_items[i]) < 0) {
            ui_alert(UI_ALERT_ERROR, "Trash", "Not everything could be deleted.", "OK");
            break;
        }
    }
    load();
    show();
}

/* ---- App ---- */

static void app_start(void)
{
    s_items = os_app_alloc(sizeof(trash_item_t) * ITEMS_MAX);
    s_form.track = -1;
    s_table.top = 0;
    load();
    show();
}

static void app_stop(void)
{
    s_items = NULL;
    s_n = 0;
}

static void app_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        show();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_TBL_SELECT && e->ctl.value < s_n) {
        open_row(e->ctl.value);
    } else if (e->type == EVT_ROW_HOLD && e->ctl.value < s_n) {
        static const char *const items[] = {"Put Back", "Delete"};
        int row = e->ctl.value;
        int c = ui_table_row_menu(&s_form, ID_TABLE, row, items, 2);
        if (c >= 0 && may_open(row)) {
            if (c == 0) {
                put_back(row);
            } else {
                delete_one(row);
            }
        } else {
            show();
        }
    } else if ((e->type == EVT_CTL_SELECT && e->ctl.id == ID_EMPTY) ||
               (e->type == EVT_MENU && e->ctl.id == CMD_EMPTY)) {
        empty();
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_ALL_BACK) {
        all_back();
    }
}

const os_app_t trash_app = {
    .name = "trash",
    .title = "Trash",
    .start = app_start,
    .handle = app_handle,
    .stop = app_stop,
    .draw_icon = icon_trash,
    .flags = OS_APP_NEEDS_CARD,
    .categories = PDA_CAT_SYSTEM,
};
