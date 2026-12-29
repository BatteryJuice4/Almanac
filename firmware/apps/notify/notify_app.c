/*
 * notify_app.c — the notification list (os/notify.h): newest first, two lines each (the
 * title and when, then the text). Tap one to open its app (it goes from the list); hold
 * it to open or delete it; Clear All empties the list; Done goes back. Opening the list
 * marks everything seen, which turns the silkscreen's mark from black to white.
 * Options > Settings... (also Settings > Notifications) chooses whether
 * opening an app clears its notifications: every app, or only the apps checked.
 */
#include "apps/notify/notify_app.h"

#include <stdio.h>
#include <string.h>

#include "apps/apps.h"
#include "hal.h"
#include "os/dt.h"
#include "os/alertsnd.h"
#include "os/notify.h"
#include "os/tr.h"
#include "os/pkg.h"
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

enum { CMD_SETTINGS = 1 };
static const ui_menu_item_t s_opt_items[] = {{CMD_SETTINGS, "Settings...", 'S'}};
static const ui_menu_t s_menus[] = {{"Options", s_opt_items, 1}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static void list_draw(ui_form_t *f);

static ui_form_t s_form = {
    .title = "Notifications",
    .widgets = s_w,
    .count = 4,
    .menu = &s_menubar,
    .draw = list_draw,
};

/* ---- Settings: clearing when an app opens ---- */

enum { ID_ALL = 1, ID_HINT, ID_APPS, ID_SET_DONE, ID_SOUNDS };

static ui_list_t s_apps_list;
static const char **s_titles; /* on the app heap: the launcher's apps */
static const char **s_names;
static uint8_t *s_checks;
static bool s_settings_mode; /* the settings page is showing */
static bool s_open_settings; /* open straight to it (from Settings) */

static ui_widget_t s_set_w[] = {
    {ID_ALL, UI_CHECK, 0, {4, 20, 232, 15}, "Clear when an app opens", NULL, 0, NULL, UI_A_WIDE},
    {ID_HINT,
     UI_LABEL,
     0,
     {4, 38, 232, 24},
     "",
     &ui_font_small,
     0,
     NULL,
     UI_A_WIDE,
     UI_S_LABEL_WRAP},
    {ID_APPS,
     UI_LIST,
     0,
     {4, 64, 232, 150},
     NULL,
     NULL,
     0,
     &s_apps_list,
     UI_A_WIDE | UI_A_TALL,
     UI_S_LIST_CHECKS},
    {ID_SET_DONE, UI_BUTTON, 0, {4, 220, 40, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_SOUNDS, UI_BUTTON, 0, {50, 220, 60, 18}, "Sounds...", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_set_form = {
    .title = "Notification Settings",
    .widgets = s_set_w,
    .count = 5,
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

/* The launcher's apps (built in, then installed), with each one's choice. */
static void load_apps(void)
{
    int cap = apps_builtin_count + pkg_count();
    s_titles = os_app_alloc(sizeof(char *) * (size_t)cap);
    s_names = os_app_alloc(sizeof(char *) * (size_t)cap);
    s_checks = os_app_alloc((size_t)cap / 8 + 1);
    int n = 0;
    if (s_titles && s_names && s_checks) {
        memset(s_checks, 0, (size_t)cap / 8 + 1);
        for (int i = 0; i < cap; i++) {
            const os_app_t *a =
                i < apps_builtin_count ? apps_builtin[i] : &pkg_get(i - apps_builtin_count)->app;
            if (a->flags & OS_APP_HIDDEN) {
                continue;
            }
            s_titles[n] = a->title;
            s_names[n] = a->name;
            if (notify_app_clears(a->name)) {
                s_checks[n / 8] |= (uint8_t)(1u << (n % 8));
            }
            n++;
        }
    }
    s_apps_list =
        (ui_list_t){.items = s_titles, .count = (int16_t)n, .sel = -1, .checks = s_checks};
}

static void show_settings(void)
{
    bool all = notify_clear_on_open();
    ui_widget_t *w = ui_form_get(&s_set_form, ID_ALL);
    w->flags = all ? UI_F_ON : 0;
    ui_form_get(&s_set_form, ID_HINT)->text =
        all ? "Opening an app clears its notifications. Turn this off to choose the apps "
              "that do."
            : "Only the apps checked here clear their notifications when they open.";
    ui_form_get(&s_set_form, ID_APPS)->flags = all ? UI_F_HIDDEN : 0;
    s_settings_mode = true;
    s_set_form.track = -1;
    ui_form_draw(&s_set_form);
}

/* Each app's check into the saved choices. */
static void save_apps(void)
{
    for (int i = 0; i < s_apps_list.count; i++) {
        notify_set_app_clears(s_names[i], (s_checks[i / 8] >> (i % 8)) & 1u);
    }
}

void notify_app_open_settings(void)
{
    s_open_settings = true;
    s_prev = os_current_app();
    os_switch_app(&notify_app);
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
    s_settings_mode = false;
    load_apps();
    if (s_open_settings) {
        show_settings();
        return;
    }
    notify_seen();
    show();
}

static void app_stop(void)
{
    if (s_settings_mode) {
        save_apps();
    }
    s_open_settings = false;
}

/* Each app's notification sound (os/alertsnd.h): a list of the apps by name with the sound
 * each plays; choosing one opens the sounds, with the app's own first. Until Cancel. */
static void app_sounds(void)
{
    int n = s_apps_list.count, sel = -1;
    size_t mark = os_app_heap_mark();
    char *lines = os_app_alloc((size_t)(n > 0 ? n : 1) * 64);
    const char **items = os_app_alloc(sizeof(char *) * (size_t)(n > 0 ? n : 1));
    int *order = os_app_alloc(sizeof(int) * (size_t)(n > 0 ? n : 1));
    if (!lines || !items || !order || n <= 0) {
        os_app_heap_release(mark);
        return;
    }
    for (int i = 0; i < n; i++) { /* by the name shown */
        int at = i;
        while (at > 0 && strcmp(tr(s_titles[order[at - 1]]), tr(s_titles[i])) > 0) {
            order[at] = order[at - 1];
            at--;
        }
        order[at] = i;
    }
    for (;;) {
        for (int k = 0; k < n; k++) {
            int i = order[k];
            char spec[ALERTSND_SPEC], t[ALERTSND_TITLE];
            if (!alertsnd_app_override(s_names[i], spec, sizeof(spec))) {
                alertsnd_app_default(s_names[i], spec, sizeof(spec));
            }
            alertsnd_title(s_names[i], spec, ALERTSND_MESSAGE, t, sizeof(t));
            snprintf(lines + k * 64, 64, "%s: %s", tr(s_titles[i]), t);
            items[k] = lines + k * 64;
        }
        sel = ui_choose(tr("Notification Sounds"), items, n, sel);
        if (sel < 0) {
            break;
        }
        int i = order[sel];
        char spec[ALERTSND_SPEC];
        alertsnd_app_override(s_names[i], spec, sizeof(spec));
        if (alertsnd_pick(s_titles[i], s_names[i], ALERTSND_MESSAGE,
                          ALERTSND_PICK_OWN | ALERTSND_PICK_SYSTEM | ALERTSND_PICK_APPS, spec,
                          sizeof(spec))) {
            alertsnd_set_app_override(s_names[i], spec);
        }
    }
    os_app_heap_release(mark);
    show_settings();
}

static void settings_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        show_settings();
        return;
    }
    if (ui_form_handle(&s_set_form, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_ALL) {
        notify_set_clear_on_open(e->ctl.value != 0);
        show_settings();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_SOUNDS) {
        app_sounds();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_SET_DONE) {
        save_apps();
        s_settings_mode = false;
        if (s_open_settings) {
            go_back(); /* to Settings */
        } else {
            show();
        }
    }
}

static void app_handle(const evt_t *e)
{
    if (s_settings_mode) {
        settings_handle(e);
        return;
    }
    if (e->type == EVT_MENU && e->ctl.id == CMD_SETTINGS) {
        show_settings();
        return;
    }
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
    .stop = app_stop,
    .flags = OS_APP_HIDDEN,
};
