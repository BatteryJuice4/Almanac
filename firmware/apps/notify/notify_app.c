/*
 * notify_app.c — the notification list (os/notify.h): newest first, two lines each (the
 * title and when, then the text). Tap one to open its app (it goes from the list); hold
 * it to open or delete it; Clear All empties the list; Done goes back. Opening the list
 * marks everything seen, which turns the silkscreen's mark from black to white.
 */
#include "apps/notify/notify_app.h"

#include <stdio.h>
#include <string.h>

#include "apps/apps.h"
#include "hal.h"
#include "os/dt.h"
#include "os/notify.h"
#include "os/tz.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/silk.h"
#include "ui/theme.h"

enum { ID_TABLE = 1, ID_TABLE_SCROLL, ID_DONE, ID_CLEAR };

#define LIST_Y 20
#define LIST_H 196

static void cell(void *ctx, int row, int col, ui_rect_t r, bool sel);

static const uint8_t s_cols[] = {0};
static ui_table_t s_table = {0, 1, 0, -1, 30, s_cols, cell, NULL, ID_TABLE_SCROLL};
static ui_scroll_t s_scroll;
static const os_app_t *s_prev;

static ui_widget_t s_w[] = {
    {ID_TABLE,
     UI_TABLE,
     UI_F_HOLD,
     {0, LIST_Y, 228, LIST_H},
     NULL,
     NULL,
     0,
     &s_table,
     UI_A_WIDE | UI_A_TALL},
    {ID_TABLE_SCROLL,
     UI_SCROLL,
     0,
     {230, LIST_Y, 10, LIST_H},
     NULL,
     NULL,
     0,
     &s_scroll,
     UI_A_RIGHT | UI_A_TALL},
    {ID_DONE, UI_BUTTON, 0, {4, 220, 40, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CLEAR, UI_BUTTON, 0, {50, 220, 60, 18}, "Clear All", NULL, 0, NULL, UI_A_BOTTOM},
};

static void list_draw(ui_form_t *f);

static ui_form_t s_form = {
    .title = "Notifications",
    .widgets = s_w,
    .count = 4,
    .draw = list_draw,
};

/* "7:05 am" today, "Dec 7" before. */
static void when_text(int64_t when, char *out, int cap)
{
    dt_t t, now;
    dt_from_secs(tz_local(when), &t);
    dt_from_secs(tz_local(hal_rtc_get()), &now);
    if (t.year == now.year && t.month == now.month && t.day == now.day) {
        dt_format_time(t.hour, t.min, out, cap);
    } else {
        dt_format_date_short(t.year, t.month, t.day, out, cap);
    }
}

static void cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    (void)col;
    const notify_t *n = notify_get(row);
    if (!n) {
        return;
    }
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    char when[24];
    when_text(n->when, when, sizeof(when));
    const ui_font_t *sf = &ui_font_small;
    int ww = ui_text_width(sf, when);
    ui_text_draw(sf, r.x + r.w - 2 - ww, r.y + 3, when, fg);
    ui_text_draw_trunc(&ui_font_bold, r.x + 3, r.y + 1, n->title, r.w - ww - 10, fg);
    ui_text_draw_trunc(&ui_font_std, r.x + 3, r.y + 15, n->text, r.w - 6, fg);
    if (!sel) {
        ui_draw_dotted_hline(r.x, r.y + r.h - 1, r.w, ui_role(UI_ROLE_TEXT));
    }
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    if (notify_count() == 0) {
        ui_draw_text_centered(&ui_font_std,
                              ui_anchor_rect(ui_rect(0, 100, 240, 16), UI_A_WIDE | UI_A_VCENTER),
                              "No notifications.", ui_role(UI_ROLE_TEXT));
    }
}

static void show(void)
{
    s_table.rows = (int16_t)notify_count();
    s_table.sel = -1;
    int max_top = s_table.rows - ui_table_visible_rows(ui_form_get(&s_form, ID_TABLE));
    if (s_table.top > max_top) {
        s_table.top = (int16_t)max_top;
    }
    if (s_table.top < 0) {
        s_table.top = 0;
    }
    ui_form_draw(&s_form);
    ui_form_sync_scrollbars(&s_form);
}

static void go_back(void)
{
    os_switch_app(s_prev ? s_prev : os_home());
}

/* Opens the notification's app; it leaves the list as the app opens (os.c). */
static void open_row(int row)
{
    const notify_t *n = notify_get(row);
    const os_app_t *app = n && n->app[0] ? apps_find(n->app) : NULL;
    if (app) {
        os_switch_app(app);
    } else {
        notify_remove(row); /* nothing to open: it was read */
        show();
    }
}

/* The silkscreen's mark. */
static void open_list(void)
{
    if (os_current_app() == &notify_app) {
        return;
    }
    s_prev = os_current_app();
    os_switch_app(&notify_app);
}

void notify_app_setup(void)
{
    ui_silk_set_notes_open(open_list);
}

static void app_start(void)
{
    s_form.track = -1;
    s_table.top = 0;
    notify_seen();
    show();
}

static void app_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        show();
        return;
    }
    if (e->type == EVT_NOTIFY) { /* one arrived while looking */
        notify_seen();
        show();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_TBL_SELECT && e->ctl.value < notify_count()) {
        open_row(e->ctl.value);
    } else if (e->type == EVT_ROW_HOLD && e->ctl.value < notify_count()) {
        static const char *const items[] = {"Open", "Delete"};
        int c = ui_table_row_menu(&s_form, ID_TABLE, e->ctl.value, items, 2);
        if (c == 0) {
            open_row(e->ctl.value);
        } else if (c == 1) {
            notify_remove(e->ctl.value);
            show();
        }
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DONE) {
        go_back();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_CLEAR) {
        notify_clear();
        go_back();
    }
}

const os_app_t notify_app = {
    .name = "notify",
    .title = "Notifications",
    .start = app_start,
    .handle = app_handle,
    .flags = OS_APP_HIDDEN,
};
