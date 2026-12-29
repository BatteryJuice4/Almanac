/*
 * clock — Clock and daily alarm, timers, stopwatch and focus timer.
 *
 * Shows the time and date (refreshed at each minute boundary, never more often), a
 * daily alarm (on/off, hour and minute), and Set Clock for the date and time. A bar in
 * the title row switches to Timers, the stopwatch (Watch) and Focus (clock_views.c, with
 * the timers kept by clock_timer.c). The alarm
 * is saved as "clock.alarm_on" / "clock.alarm" (minute of the day) and re-armed at boot by
 * clock_init(), so it survives reboots. When it rings the OS shows the alert (os/alarm.c)
 * in whatever app is open.
 */
#include "apps/clock/clock.h"

#include <stdio.h>
#include <string.h>

#include "apps/clock/clock_timer.h"
#include "apps/clock/clock_views.h"
#include "apps/icons.h"
#include "apps/settings/set_pages.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/alertsnd.h"
#include "os/radio.h"
#include "os/tz.h"
#include "os/tr.h"
#include "ui/form.h"
#include "pda.h"

#define DEFAULT_ALARM (7 * 60) /* 7:00 am */

/* ---- Alarm service --------------------------------------------------------------------- */

static void arm(void);

static void fired(void)
{
    arm(); /* daily: same time tomorrow */
}

static void arm(void)
{
    if (cfg_get_bool("clock.alarm_on", false)) {
        int minute = (int)cfg_get_int("clock.alarm", DEFAULT_ALARM);
        alarm_set(ALARM_CLOCK, alarm_next_daily(hal_rtc_get(), minute), tr("Daily alarm"), fired);
        alarm_set_sound(ALARM_CLOCK, cfg_get_str("clock.alarm_sound", "")); /* "" = system's */
    } else {
        alarm_set(ALARM_CLOCK, -1, NULL, NULL);
    }
}

void clock_init(void)
{
    alarm_set_rearm(ALARM_CLOCK, arm);
    arm();
    ctimer_init();
}

/* ---- Main view ------------------------------------------------------------------------- */

enum {
    ID_FACE = 1,
    ID_ALARM_ON,
    ID_ALARM_TIME,
    ID_HOUR_LABEL,
    ID_HOUR_DN,
    ID_HOUR_UP,
    ID_MIN_LABEL,
    ID_MIN_DN,
    ID_MIN_UP,
    ID_RADIO,
    ID_SOUND_L,
    ID_SOUND,
    ID_SET,
};

static void face_draw(ui_widget_t *w);
static ui_gadget_t s_face = {face_draw, NULL};
static char s_alarm_text[16], s_sound_text[ALERTSND_TITLE];

static ui_widget_t s_w[] = {
    {ID_FACE, UI_GADGET, 0, {0, 20, 240, 66}, NULL, NULL, 0, &s_face, UI_A_WIDE},
    {ID_ALARM_ON, UI_CHECK, 0, {8, 100, 100, 16}, "Daily alarm", NULL, 0, NULL, UI_A_HCENTER},
    {ID_ALARM_TIME, UI_LABEL, UI_F_RIGHT, {120, 100, 112, 16}, s_alarm_text, &ui_font_bold, 0,
     NULL, UI_A_HCENTER},
    {ID_HOUR_LABEL, UI_LABEL, UI_F_RIGHT, {8, 126, 44, 18}, "Hour", NULL, 0, NULL, UI_A_HCENTER},
    {ID_HOUR_DN, UI_REPEAT, 0, {56, 126, 26, 18}, "-", NULL, 0, NULL, UI_A_HCENTER},
    {ID_HOUR_UP, UI_REPEAT, 0, {86, 126, 26, 18}, "+", NULL, 0, NULL, UI_A_HCENTER},
    {ID_MIN_LABEL, UI_LABEL, UI_F_RIGHT, {118, 126, 52, 18}, "Minute", NULL, 0, NULL, UI_A_HCENTER},
    {ID_MIN_DN, UI_REPEAT, 0, {174, 126, 26, 18}, "-", NULL, 0, NULL, UI_A_HCENTER},
    {ID_MIN_UP, UI_REPEAT, 0, {204, 126, 26, 18}, "+", NULL, 0, NULL, UI_A_HCENTER},
    {ID_RADIO, UI_CHECK, UI_F_HIDDEN, {8, 152, 160, 16}, "Wake to radio", NULL, 0, NULL, UI_A_HCENTER},
    {ID_SOUND_L, UI_LABEL, UI_F_RIGHT, {8, 177, 52, 16}, "Sound:", NULL, 0, NULL, UI_A_HCENTER},
    {ID_SOUND, UI_BUTTON, 0, {64, 176, 136, 18}, s_sound_text, NULL, 0, NULL, UI_A_HCENTER},
    {ID_SET, UI_BUTTON, 0, {4, 220, 72, 18}, "Set Clock", NULL, 0, NULL, UI_A_BOTTOM},
    CLOCK_BAR_WIDGETS,
};

static const ui_menu_item_t s_opt_items[] = {{CLOCK_CMD_TIMER_SOUND, "Timer Sound...", 0}};
static const ui_menu_t s_menus[] = {{"Options", s_opt_items, 1}};
const ui_menubar_t clock_menubar = {s_menus, 1};

static ui_form_t s_form = {
    .title = "Clock",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
    .menu = &clock_menubar,
};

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

static void update_alarm_widgets(bool draw)
{
    bool on = cfg_get_bool("clock.alarm_on", false);
    int minute = (int)cfg_get_int("clock.alarm", DEFAULT_ALARM);
    dt_format_time(minute / 60, minute % 60, s_alarm_text, sizeof(s_alarm_text));
    s_w[1].flags = on ? UI_F_ON : 0;
    for (int i = 2; i <= 8; i++) {
        uint8_t keep = s_w[i].flags & UI_F_RIGHT;
        s_w[i].flags = keep | (on ? 0 : UI_F_DISABLED);
    }
    /* Wake to radio: with a receiver (built in or a module), or once chosen (a module that
     * is not plugged in now: the buzzer rings instead). */
    bool radio = cfg_get_bool("clock.radio", false);
    s_w[9].flags = (uint8_t)((radio ? UI_F_ON : 0) | (on ? 0 : UI_F_DISABLED) |
                             (radio || radio_there() ? 0 : UI_F_HIDDEN));
    /* Its sound (the radio's station instead when it wakes to the radio and one is there). */
    alertsnd_title("", cfg_get_str("clock.alarm_sound", ""), ALERTSND_ALARM, s_sound_text,
                   sizeof(s_sound_text));
    if (!cfg_get_str("clock.alarm_sound", "")[0]) {
        snprintf(s_sound_text, sizeof(s_sound_text), "%s", tr("System sound"));
    }
    s_w[10].flags = (uint8_t)(UI_F_RIGHT | (on ? 0 : UI_F_DISABLED));
    s_w[11].flags = on ? 0 : UI_F_DISABLED;
    if (draw) {
        for (int i = 1; i <= 11; i++) {
            ui_form_draw_widget(&s_form, s_w[i].id);
        }
    }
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
    update_alarm_widgets(false);
    ui_form_draw(&s_form);
    tick(false);
}

static void show_set(void)
{
    s_cur = &s_set_form;
    dt_from_secs(tz_now(), &s_edit);
    s_edit.sec = 0;
    ui_form_draw(&s_set_form);
}

static void adjust_alarm(int delta_min)
{
    int minute = (int)cfg_get_int("clock.alarm", DEFAULT_ALARM);
    minute = ((minute + delta_min) % 1440 + 1440) % 1440;
    cfg_set_int("clock.alarm", minute);
    update_alarm_widgets(true);
    arm();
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
    }
}

static void clock_handle(const evt_t *e)
{
    if (e->type == EVT_MENU && (e->ctl.id == CLOCK_CMD_TIMER_SOUND || e->ctl.id == CLOCK_CMD_ALARM_SOUND)) {
        clock_menu(e->ctl.id);
        ui_form_draw(s_cur);
        return;
    }
    if (s_cur != &s_form && s_cur != &s_set_form) { /* Timers, Watch, Focus */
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
        ui_form_draw(s_cur);
        return;
    }
    if (ui_form_handle(s_cur, e)) {
        return;
    }
    if (e->type == EVT_NIL) {
        tick(true);
        return;
    }
    bool sel = e->type == EVT_CTL_SELECT || e->type == EVT_CTL_REPEAT;
    if (!sel) {
        return;
    }
    if (s_cur == &s_form) {
        switch (e->ctl.id) {
        case ID_ALARM_ON:
            cfg_set_bool("clock.alarm_on", e->ctl.value != 0);
            cfg_save(); /* adjustments are saved when the app stops */
            update_alarm_widgets(true);
            arm();
            break;
        case ID_RADIO:
            cfg_set_bool("clock.radio", e->ctl.value != 0);
            cfg_save();
            update_alarm_widgets(true);
            break;
        case ID_HOUR_DN: adjust_alarm(-60); break;
        case ID_HOUR_UP: adjust_alarm(60); break;
        case ID_MIN_DN: adjust_alarm(-1); break;
        case ID_MIN_UP: adjust_alarm(1); break;
        case ID_SET: show_set(); break;
        case ID_SOUND: {
            char spec[ALERTSND_SPEC];
            snprintf(spec, sizeof(spec), "%s", cfg_get_str("clock.alarm_sound", ""));
            if (!spec[0]) {
                snprintf(spec, sizeof(spec), "system");
            }
            if (alertsnd_pick("Alarm Sound", "", ALERTSND_ALARM, ALERTSND_PICK_SYSTEM, spec,
                              sizeof(spec))) {
                cfg_set_str("clock.alarm_sound", strcmp(spec, "system") ? spec : "");
                cfg_save();
                arm();
            }
            update_alarm_widgets(false);
            ui_form_draw(&s_form);
            break;
        }
        default:
            if (e->ctl.id >= CLOCK_BAR_ID && e->ctl.id < CLOCK_BAR_ID + CLOCK_VIEWS) {
                clock_show_view(e->ctl.id - CLOCK_BAR_ID);
            }
            break;
        }
    } else {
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
}

const os_app_t clock_app = {
    .name = "clock",
    .title = "Clock",
    .start = clock_start,
    .handle = clock_handle,
    .draw_icon = icon_clock,
    .categories = PDA_CAT_UTILITIES,
};
