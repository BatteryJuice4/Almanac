/*
 * clock — the Clock: the time, alarms, timers, stopwatch and focus timer.
 *
 * The main view shows the time and date (refreshed at each minute boundary, never more often)
 * and the alarms (clock_alarm.h, up to CALARM_MAX), each with a box that turns it on or off;
 * tapping one opens it to change its time, the days it repeats on, its label, sound and
 * whether it wakes to the radio. Set Clock sets the date and time. A bar in the title row
 * switches to Timers, the stopwatch (Watch) and Focus (clock_views.c, with the timers kept by
 * clock_timer.c). When an alarm rings the OS shows the alert (os/alarm.c) in whatever app is
 * open.
 */
#include "apps/clock/clock.h"

#include <stdio.h>
#include <string.h>

#include "apps/clock/clock_alarm.h"
#include "apps/clock/clock_timer.h"
#include "apps/clock/clock_views.h"
#include "apps/icons.h"
#include "apps/settings/set_pages.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/alertsnd.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/radio.h"
#include "os/tr.h"
#include "os/tz.h"
#include "ui/form.h"
#include "ui/pick.h"
#include "ui/toast.h"
#include "pda.h"

void clock_init(void)
{
    calarm_init();
    ctimer_init();
}

/* ---- Main view: the time and the alarms ------------------------------------------------ */

enum {
    ID_FACE = 1,
    ID_TABLE,
    ID_SCROLL,
    ID_EMPTY,
    ID_NEW,
    ID_SET,
};

#define ROW_H     16
#define LIST_Y    82
#define LIST_ROWS 8
#define COL_CHECK 0
#define COL_TIME  1
#define COL_TEXT  2

static void face_draw(ui_widget_t *w);
static void alarm_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static ui_gadget_t s_face = {face_draw, NULL};
static uint8_t s_cols[] = {17, 70, 0};
static ui_table_t s_table = {0, 3, 0, -1, ROW_H, s_cols, alarm_cell, NULL, ID_SCROLL, .key_col = COL_TEXT};
static ui_scroll_t s_scroll;

static ui_widget_t s_w[] = {
    {ID_FACE, UI_GADGET, 0, {0, 20, 240, 60}, NULL, NULL, 0, &s_face, UI_A_WIDE},
    {ID_TABLE, UI_TABLE, 0, {0, LIST_Y, 228, LIST_ROWS * ROW_H}, NULL, NULL, 0, &s_table,
     UI_A_WIDE | UI_A_TALL},
    {ID_SCROLL, UI_SCROLL, 0, {230, LIST_Y, 10, LIST_ROWS * ROW_H}, NULL, NULL, 0, &s_scroll,
     UI_A_RIGHT | UI_A_TALL},
    {ID_EMPTY, UI_LABEL, UI_F_CENTER, {20, 130, 200, 16}, "No alarms yet: tap New.", NULL, 0, NULL,
     UI_A_HCENTER | UI_A_VCENTER},
    {ID_NEW, UI_BUTTON, 0, {4, 220, 40, 18}, "New", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_SET, UI_BUTTON, 0, {50, 220, 72, 18}, "Set Clock", NULL, 0, NULL, UI_A_BOTTOM},
    CLOCK_BAR_WIDGETS,
};

static const ui_menu_item_t s_opt_items[] = {{CLOCK_CMD_ALARM_SOUND, "Alarm Sound...", 0},
                                             {CLOCK_CMD_TIMER_SOUND, "Timer Sound...", 0}};
static const ui_menu_t s_menus[] = {{"Options", s_opt_items, 2}};
const ui_menubar_t clock_menubar = {s_menus, 1};

static ui_form_t s_form = {
    .title = "Clock",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
    .menu = &clock_menubar,
};

/* The alarms while the Clock is open, in the app heap (clock_alarm.c keeps them in the file). */
static calarm_t *s_alarms;
static int s_n;

/* ---- Alarm editor ---------------------------------------------------------------------- */

enum {
    ID_A_TIME_L = 1,
    ID_A_TIME,
    ID_A_ON,
    ID_A_REPEAT_L,
    ID_A_REPEAT,
    ID_A_DAY0, /* .. ID_A_DAY0 + 6, in the week's order */
    ID_A_LABEL_L = ID_A_DAY0 + 7,
    ID_A_LABEL,
    ID_A_SOUND_L,
    ID_A_SOUND,
    ID_A_RADIO,
    ID_A_OK,
    ID_A_CANCEL,
    ID_A_DELETE,
};

static char s_atime[16], s_arepeat[48], s_asound_text[ALERTSND_TITLE];
static char s_alabel[CALARM_LABEL_MAX];
static calarm_t s_aed;  /* the alarm being changed */
static int s_aedit = -1; /* its index, -1 for a new one */
static ui_field_t s_alabel_field = {.buf = s_alabel, .cap = sizeof(s_alabel), .editable = true};

#define DAY(col)                                                                                   \
    {(uint16_t)(ID_A_DAY0 + (col)), UI_PUSH, 0, {(int16_t)(22 + (col) * 28), 66, 29, 16}, "", NULL, 0, \
     NULL, 0, UI_S_PUSH_SEGMENT}

static ui_widget_t s_aw[] = {
    {ID_A_TIME_L, UI_LABEL, UI_F_RIGHT, {4, 27, 56, 14}, "Time:", &ui_font_bold, 0, NULL},
    {ID_A_TIME, UI_SELECTOR, 0, {64, 26, 90, 16}, s_atime, NULL, 0, NULL},
    {ID_A_ON, UI_CHECK, 0, {170, 26, 64, 16}, "On", NULL, 0, NULL},
    {ID_A_REPEAT_L, UI_LABEL, UI_F_RIGHT, {4, 48, 56, 14}, "Repeat:", &ui_font_bold, 0, NULL},
    {ID_A_REPEAT, UI_LABEL, 0, {64, 47, 172, 17}, s_arepeat, NULL, 0, NULL},
    DAY(0), DAY(1), DAY(2), DAY(3), DAY(4), DAY(5), DAY(6),
    {ID_A_LABEL_L, UI_LABEL, UI_F_RIGHT, {4, 92, 56, 14}, "Label:", &ui_font_bold, 0, NULL},
    {ID_A_LABEL, UI_FIELD, 0, {64, 92, 170, 14}, NULL, NULL, 0, &s_alabel_field, UI_A_WIDE},
    {ID_A_SOUND_L, UI_LABEL, UI_F_RIGHT, {4, 114, 56, 14}, "Sound:", &ui_font_bold, 0, NULL},
    {ID_A_SOUND, UI_SELECTOR, 0, {64, 113, 150, 16}, s_asound_text, NULL, 0, NULL},
    {ID_A_RADIO, UI_CHECK, UI_F_HIDDEN, {62, 136, 160, 16}, "Wake to radio", NULL, 0, NULL},
    {ID_A_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM, UI_S_BUTTON_DEFAULT},
    {ID_A_CANCEL, UI_BUTTON, 0, {46, 220, 56, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_A_DELETE, UI_BUTTON, 0, {108, 220, 56, 18}, "Delete", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_aform = {.title = "Alarm", .widgets = s_aw, .count = sizeof(s_aw) / sizeof(s_aw[0])};

/* ---- Set Clock view -------------------------------------------------------------------- */

enum {
    ID_SET_FACE = 1,
    ID_S_HOUR_L, ID_S_HOUR_DN, ID_S_HOUR_UP,
    ID_S_MIN_L, ID_S_MIN_DN, ID_S_MIN_UP,
    ID_S_DAY_L, ID_S_DAY_DN, ID_S_DAY_UP,
    ID_S_MON_L, ID_S_MON_DN, ID_S_MON_UP,
    ID_S_YEAR_L, ID_S_YEAR_DN, ID_S_YEAR_UP,
    ID_S_OK, ID_S_CANCEL,
};

static void set_face_draw(ui_widget_t *w);
static ui_gadget_t s_set_face = {set_face_draw, NULL};

#define ROW(y, idl, text, iddn, idup, x)                                                         \
    {idl, UI_LABEL, UI_F_RIGHT, {x, y, 48, 18}, text, NULL, 0, NULL, UI_A_HCENTER},            \
        {iddn, UI_REPEAT, 0, {(int16_t)(x + 52), y, 26, 18}, "-", NULL, 0, NULL, UI_A_HCENTER}, \
        {idup, UI_REPEAT, 0, {(int16_t)(x + 82), y, 26, 18}, "+", NULL, 0, NULL, UI_A_HCENTER}

static ui_widget_t s_set_w[] = {
    {ID_SET_FACE, UI_GADGET, 0, {0, 20, 240, 60}, NULL, NULL, 0, &s_set_face, UI_A_WIDE},
    ROW(92, ID_S_HOUR_L, "Hour", ID_S_HOUR_DN, ID_S_HOUR_UP, 4),
    ROW(92, ID_S_MIN_L, "Minute", ID_S_MIN_DN, ID_S_MIN_UP, 122),
    ROW(118, ID_S_DAY_L, "Day", ID_S_DAY_DN, ID_S_DAY_UP, 4),
    ROW(118, ID_S_MON_L, "Month", ID_S_MON_DN, ID_S_MON_UP, 122),
    ROW(144, ID_S_YEAR_L, "Year", ID_S_YEAR_DN, ID_S_YEAR_UP, 4),
    {ID_S_OK, UI_BUTTON, 0, {4, 220, 36, 18}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_S_CANCEL, UI_BUTTON, 0, {46, 220, 56, 18}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_set_form = {
    .title = "Set Clock",
    .widgets = s_set_w,
    .count = (int)(sizeof(s_set_w) / sizeof(s_set_w[0])),
};

/* ---- State ----------------------------------------------------------------------------- */

static ui_form_t *s_cur;
static dt_t s_edit; /* Set Clock working copy */

static void draw_time_date(ui_rect_t r, const dt_t *t)
{
    char tm[16], date[40];
    dt_format_time(t->hour, t->min, tm, sizeof(tm));
    dt_format_date_full(t->year, t->month, t->day, date, sizeof(date));
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_draw_text_centered(&ui_font_large, ui_rect(r.x, r.y + 6, r.w, 26), tm,
                          ui_role(UI_ROLE_TEXT));
    ui_draw_text_centered(&ui_font_std, ui_rect(r.x, r.y + 36, r.w, 16), date,
                          ui_role(UI_ROLE_TEXT));
}

static void face_draw(ui_widget_t *w)
{
    dt_t t;
    dt_from_secs(tz_now(), &t);
    draw_time_date(w->r, &t);
    ui_fb_hline(w->r.x + 8, w->r.y + w->r.h - 2, w->r.w - 16, ui_role(UI_ROLE_FRAME));
}

static void set_face_draw(ui_widget_t *w)
{
    draw_time_date(w->r, &s_edit);
}

/* A row: its box (on or off), its time, then its label and days ("Work · Weekdays"). */
static void alarm_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    if (!s_alarms || row < 0 || row >= s_n) {
        return;
    }
    const calarm_t *a = &s_alarms[row];
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    if (col == COL_CHECK) {
        int bx = r.x + 4, by = r.y + (r.h - 10) / 2;
        ui_fb_rect(bx, by, 10, 10, sel ? fg : ui_role(UI_ROLE_FRAME));
        if (a->on) {
            ui_draw_check(bx + 1, by + 1, sel ? fg : ui_role(UI_ROLE_ACCENT));
        }
        return;
    }
    if (col == COL_TIME) {
        char tm[16];
        dt_format_time(a->minute / 60, a->minute % 60, tm, sizeof(tm));
        ui_text_draw(&ui_font_bold, r.x + 2, ui_text_center_y(&ui_font_bold, r.y, r.h), tm, fg);
        return;
    }
    char days[48], text[CALARM_LABEL_MAX + 56];
    calarm_days_text(a->days, days, sizeof(days));
    if (a->label[0]) {
        snprintf(text, sizeof(text), "%s · %s", a->label, days);
    } else {
        snprintf(text, sizeof(text), "%s", days);
    }
    ui_text_draw_trunc(&ui_font_std, r.x + 2, ui_text_center_y(&ui_font_std, r.y, r.h), text,
                       r.w - 4, a->on || sel ? fg : ui_role(UI_ROLE_FRAME));
}

static void list_sync(void)
{
    s_table.rows = (int16_t)s_n;
    if (s_table.sel >= s_n) {
        s_table.sel = -1;
    }
    ui_form_get(&s_form, ID_EMPTY)->flags = (uint8_t)(UI_F_CENTER | (s_n ? UI_F_HIDDEN : 0));
    ui_form_get(&s_form, ID_NEW)->flags = s_alarms && s_n < CALARM_MAX ? 0 : UI_F_DISABLED;
}

/* Reads the alarms again (one that rang once has turned itself off meanwhile). */
static void reload(void)
{
    s_n = s_alarms ? calarm_load(s_alarms, CALARM_MAX) : 0;
}

/* Repaints the face and schedules the next refresh at the minute boundary. */
static void tick(bool draw)
{
    if (draw && s_cur == &s_form) {
        ui_form_draw_widget(&s_form, ID_FACE);
    }
    int64_t into = hal_rtc_get() % 60;
    os_set_timeout((int32_t)((60 - (into < 0 ? into + 60 : into)) * 1000));
}

static void show_main(void)
{
    s_cur = &s_form;
    clock_bar_setup(&s_form, CLOCK_VIEW_CLOCK);
    list_sync();
    ui_form_draw(&s_form);
    ui_form_sync_scrollbars(&s_form);
    tick(false);
}

static void show_set(void)
{
    s_cur = &s_set_form;
    dt_from_secs(tz_now(), &s_edit);
    s_edit.sec = 0;
    ui_form_draw(&s_set_form);
}

/* Sorted by time (stable), saved and armed. Returns where alarm `keep` went. */
static int save_list(int keep)
{
    for (int i = 1; i < s_n; i++) {
        calarm_t a = s_alarms[i];
        int j = i;
        while (j > 0 && s_alarms[j - 1].minute > a.minute) {
            s_alarms[j] = s_alarms[j - 1];
            keep = keep == j - 1 ? j : keep;
            j--;
        }
        keep = keep == i ? j : keep;
        s_alarms[j] = a;
    }
    if (!calarm_save(s_alarms, s_n)) {
        ui_alert(UI_ALERT_ERROR, "Clock", "The alarms could not be saved.", "OK");
    }
    return keep;
}

/* ---- The editor ------------------------------------------------------------------------ */

static void editor_sync(void)
{
    dt_format_time(s_aed.minute / 60, s_aed.minute % 60, s_atime, sizeof(s_atime));
    calarm_days_text(s_aed.days, s_arepeat, sizeof(s_arepeat));
    ui_form_get(&s_aform, ID_A_ON)->flags = s_aed.on ? UI_F_ON : 0;
    for (int col = 0; col < 7; col++) {
        ui_widget_t *w = ui_form_get(&s_aform, (uint16_t)(ID_A_DAY0 + col));
        int wday = dt_col_wday(col);
        w->text = dt_wday_short[wday];
        w->flags = (s_aed.days & (1u << wday)) ? UI_F_ON : 0;
    }
    if (s_aed.sound[0]) {
        alertsnd_title("", s_aed.sound, ALERTSND_ALARM, s_asound_text, sizeof(s_asound_text));
    } else {
        snprintf(s_asound_text, sizeof(s_asound_text), "%s", tr("Clock's sound"));
    }
    /* Wake to radio: with a receiver (built in or a module), or once chosen (a module that is
     * not plugged in now: the alarm's sound rings instead). */
    ui_form_get(&s_aform, ID_A_RADIO)->flags =
        (uint8_t)((s_aed.radio ? UI_F_ON : 0) | (s_aed.radio || radio_there() ? 0 : UI_F_HIDDEN));
}

static void editor_show(int i)
{
    s_aedit = i;
    if (i >= 0) {
        s_aed = s_alarms[i];
        s_aform.title = "Edit Alarm";
    } else {
        calarm_new(&s_aed);
        s_aform.title = "New Alarm";
    }
    snprintf(s_alabel, sizeof(s_alabel), "%s", s_aed.label);
    ui_form_get(&s_aform, ID_A_DELETE)->flags = i >= 0 ? 0 : UI_F_HIDDEN;
    editor_sync();
    s_cur = &s_aform;
    os_set_timeout(-1);
    ui_field_set_text(&s_aform, ID_A_LABEL, s_alabel);
    ui_form_draw(&s_aform);
}

static calarm_t s_undo; /* the alarm deleted last, for Undo */
static int s_undo_at = -1;
static uint16_t s_undo_toast;

static void editor_done(bool ok)
{
    int at = s_table.sel;
    if (ok) {
        snprintf(s_aed.label, sizeof(s_aed.label), "%s", s_alabel);
        if (s_aedit < 0 && s_n < CALARM_MAX) {
            at = s_n;
            s_alarms[s_n++] = s_aed;
        } else if (s_aedit >= 0) {
            at = s_aedit;
            s_alarms[at] = s_aed;
        }
        at = save_list(at);
    }
    s_table.sel = (int16_t)at;
    show_main();
    if (at >= 0) {
        ui_table_show_row(ui_form_get(&s_form, ID_TABLE), at);
    }
}

static void editor_delete(void)
{
    if (s_aedit < 0 || s_aedit >= s_n) {
        return;
    }
    s_undo = s_alarms[s_aedit];
    s_undo_at = s_aedit;
    memmove(&s_alarms[s_aedit], &s_alarms[s_aedit + 1], (size_t)(s_n - s_aedit - 1) * sizeof(calarm_t));
    s_n--;
    save_list(-1);
    s_table.sel = -1;
    show_main();
    s_undo_toast = ui_toast("Alarm deleted", "Undo", 0);
}

static void undo_delete(void)
{
    if (s_undo_at < 0 || !s_alarms || s_n >= CALARM_MAX) {
        return;
    }
    int at = s_undo_at <= s_n ? s_undo_at : s_n;
    memmove(&s_alarms[at + 1], &s_alarms[at], (size_t)(s_n - at) * sizeof(calarm_t));
    s_alarms[at] = s_undo;
    s_n++;
    s_undo_at = -1;
    s_table.sel = (int16_t)save_list(at);
    if (s_cur == &s_form) {
        show_main();
    }
}

static void editor_handle(const evt_t *e)
{
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    uint16_t id = e->ctl.id;
    if (id >= ID_A_DAY0 && id < ID_A_DAY0 + 7) { /* a day: on or off */
        s_aed.days ^= (uint8_t)(1u << dt_col_wday(id - ID_A_DAY0));
        editor_sync();
        for (int col = 0; col < 7; col++) {
            ui_form_draw_widget(&s_aform, (uint16_t)(ID_A_DAY0 + col));
        }
        ui_form_draw_widget(&s_aform, ID_A_REPEAT);
        return;
    }
    switch (id) {
    case ID_A_TIME: {
        int m = s_aed.minute;
        if (ui_pick_time_one("Alarm Time", &m, false) && m >= 0) {
            s_aed.minute = (int16_t)m;
        }
        editor_sync();
        ui_form_draw(&s_aform);
        break;
    }
    case ID_A_ON: s_aed.on = e->ctl.value != 0; break;
    case ID_A_RADIO: s_aed.radio = e->ctl.value != 0; break;
    case ID_A_SOUND: {
        /* "Default" here is the Clock's alarm sound */
        char spec[ALERTSND_SPEC];
        snprintf(spec, sizeof(spec), "%s", s_aed.sound);
        if (alertsnd_pick("Alarm Sound", "", ALERTSND_ALARM, ALERTSND_PICK_DEFAULT, spec, sizeof(spec))) {
            snprintf(s_aed.sound, sizeof(s_aed.sound), "%s", spec);
        }
        editor_sync();
        ui_form_draw(&s_aform);
        break;
    }
    case ID_A_OK: editor_done(true); break;
    case ID_A_CANCEL: editor_done(false); break;
    case ID_A_DELETE: editor_delete(); break;
    default: break;
    }
}

static int wrap(int v, int lo, int hi)
{
    int n = hi - lo + 1;
    return ((v - lo) % n + n) % n + lo;
}

static void adjust_edit(uint16_t id)
{
    dt_t *t = &s_edit;
    switch (id) {
    case ID_S_HOUR_DN: t->hour = (int8_t)wrap(t->hour - 1, 0, 23); break;
    case ID_S_HOUR_UP: t->hour = (int8_t)wrap(t->hour + 1, 0, 23); break;
    case ID_S_MIN_DN: t->min = (int8_t)wrap(t->min - 1, 0, 59); break;
    case ID_S_MIN_UP: t->min = (int8_t)wrap(t->min + 1, 0, 59); break;
    case ID_S_MON_DN: t->month = (int8_t)wrap(t->month - 1, 1, 12); break;
    case ID_S_MON_UP: t->month = (int8_t)wrap(t->month + 1, 1, 12); break;
    case ID_S_YEAR_DN: t->year = (int16_t)(t->year > 2000 ? t->year - 1 : 2000); break;
    case ID_S_YEAR_UP: t->year = (int16_t)(t->year < 2099 ? t->year + 1 : 2099); break;
    default: break;
    }
    int dim = dt_days_in_month(t->year, t->month);
    if (id == ID_S_DAY_DN) {
        t->day = (int8_t)wrap(t->day - 1, 1, dim);
    } else if (id == ID_S_DAY_UP) {
        t->day = (int8_t)wrap(t->day + 1, 1, dim);
    } else if (t->day > dim) {
        t->day = (int8_t)dim;
    }
    t->wday = (int8_t)dt_weekday(t->year, t->month, t->day);
    ui_form_draw_widget(&s_set_form, ID_SET_FACE);
}

/* ---- App ------------------------------------------------------------------------------- */

static int s_view; /* the view last shown: the Clock reopens on it */

void clock_show_view(int v)
{
    s_view = v;
    if (v == CLOCK_VIEW_CLOCK) {
        show_main();
    } else {
        s_cur = cview_show(v);
    }
}

static bool s_open_set, s_set_back; /* from Settings: Set Clock, then back there */

void clock_open_set(void)
{
    s_open_set = true;
    os_switch_app(&clock_app);
}

static void set_done(void)
{
    if (s_set_back) {
        os_switch_app(&datetime_app);
    } else {
        show_main();
    }
}

static void clock_start(void)
{
    s_alarms = os_app_alloc(CALARM_MAX * sizeof(calarm_t));
    reload();
    s_table.sel = -1;
    s_table.top = 0;
    s_undo_at = -1;
    s_undo_toast = 0;
    s_set_back = s_open_set;
    s_open_set = false;
    if (s_set_back) {
        show_set();
        return;
    }
    clock_show_view(s_view);
}

void clock_menu(uint16_t cmd)
{
    if (cmd == CLOCK_CMD_TIMER_SOUND) { /* the timers' sound, for those without their own */
        char spec[ALERTSND_SPEC];
        snprintf(spec, sizeof(spec), "%s", ctimer_default_sound()[0] ? ctimer_default_sound() : "system");
        if (alertsnd_pick("Timer Sound", "", ALERTSND_ALARM, ALERTSND_PICK_SYSTEM, spec, sizeof(spec))) {
            ctimer_set_default_sound(strcmp(spec, "system") ? spec : "");
        }
    } else if (cmd == CLOCK_CMD_ALARM_SOUND) { /* the Clock's sound, for alarms without their own */
        char spec[ALERTSND_SPEC];
        snprintf(spec, sizeof(spec), "%s", calarm_default_sound()[0] ? calarm_default_sound() : "system");
        if (alertsnd_pick("Alarm Sound", "", ALERTSND_ALARM, ALERTSND_PICK_SYSTEM, spec, sizeof(spec))) {
            calarm_set_default_sound(strcmp(spec, "system") ? spec : "");
        }
    }
}

static void main_handle(const evt_t *e)
{
    if (e->type == EVT_TBL_SELECT && e->ctl.id == ID_TABLE) {
        int row = e->ctl.value;
        if (row < 0 || row >= s_n) {
            return;
        }
        if (e->ctl.col == COL_CHECK) { /* on or off, where it is */
            s_alarms[row].on = !s_alarms[row].on;
            s_table.sel = (int16_t)save_list(row);
            ui_form_draw_widget(&s_form, ID_TABLE);
        } else {
            editor_show(row);
        }
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    switch (e->ctl.id) {
    case ID_NEW:
        if (s_alarms && s_n < CALARM_MAX) {
            editor_show(-1);
        }
        break;
    case ID_SET: show_set(); break;
    default:
        if (e->ctl.id >= CLOCK_BAR_ID && e->ctl.id < CLOCK_BAR_ID + CLOCK_VIEWS) {
            clock_show_view(e->ctl.id - CLOCK_BAR_ID);
        }
        break;
    }
}

static void clock_handle(const evt_t *e)
{
    if (e->type == EVT_TOAST) {
        if (e->ctl.id == s_undo_toast) {
            s_undo_toast = 0;
            if (e->ctl.value) {
                undo_delete();
            }
        }
        return;
    }
    if (e->type == EVT_MENU && (e->ctl.id == CLOCK_CMD_TIMER_SOUND || e->ctl.id == CLOCK_CMD_ALARM_SOUND)) {
        clock_menu(e->ctl.id);
        ui_form_draw(s_cur);
        return;
    }
    if (s_cur != &s_form && s_cur != &s_set_form && s_cur != &s_aform) { /* Timers, Watch, Focus */
        if (e->type == EVT_REDRAW) {
            cview_handle(e);
            return;
        }
        if (ui_form_handle(cview_form(), e)) {
            return;
        }
        if (e->type == EVT_CTL_SELECT && e->ctl.id >= CLOCK_BAR_ID &&
            e->ctl.id < CLOCK_BAR_ID + CLOCK_VIEWS) {
            clock_show_view(e->ctl.id - CLOCK_BAR_ID);
            return;
        }
        cview_handle(e);
        s_cur = cview_form();
        return;
    }
    if (e->type == EVT_REDRAW) {
        if (s_cur == &s_form) { /* an alarm rang over it: a once-only one is off now */
            reload();
            list_sync();
            ui_form_draw(s_cur);
            ui_form_sync_scrollbars(s_cur);
        } else {
            ui_form_draw(s_cur);
        }
        return;
    }
    if (ui_form_handle(s_cur, e)) {
        return;
    }
    if (e->type == EVT_NIL) {
        tick(true);
        return;
    }
    if (s_cur == &s_form) {
        main_handle(e);
        return;
    }
    if (s_cur == &s_aform) {
        editor_handle(e);
        return;
    }
    if (e->type != EVT_CTL_SELECT && e->type != EVT_CTL_REPEAT) {
        return;
    }
    if (e->ctl.id == ID_S_OK) {
        hal_rtc_set(tz_utc(dt_to_secs(&s_edit)));
        alarm_rearm_all(); /* every next occurrence depends on the new time */
        set_done();
    } else if (e->ctl.id == ID_S_CANCEL) {
        set_done();
    } else {
        adjust_edit(e->ctl.id);
    }
}

const os_app_t clock_app = {
    .name = "clock",
    .title = "Clock",
    .start = clock_start,
    .handle = clock_handle,
    .draw_icon = icon_clock,
    .categories = PDA_CAT_UTILITIES,
};
