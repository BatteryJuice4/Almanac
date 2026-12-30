/*
 * set_pages — the small pages of Settings: Display, Date and Time, Buttons, About and Reset.
 * (Power is set_power.c.) Each is an app hidden from the launcher; Done goes back to the list.
 */
#include "apps/settings/set_pages.h"

#include <stdio.h>
#include <string.h>

#include "apps/apps.h"
#include "apps/clock/clock.h"
#include "apps/settings/settings.h"
#include "hal.h"
#include "os/announce.h"
#include "os/screenrd.h"
#include "os/safe.h"
#include "os/backup.h"
#include "os/battery.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/alertsnd.h"
#include "os/notify.h"
#include "os/pkg.h"
#include "os/sounds.h"
#include "os/torch.h"
#include "os/tz.h"
#include "os/words.h"
#include "os/wxwatch.h"
#include "pda.h"
#include "os/tr.h"
#include "ui/say.h"
#include "ui/form.h"
#include "ui/textcmp.h"
#include "ui/theme.h"

#define DONE_WIDGET(id) {id, UI_BUTTON, 0, {6, 218, 44, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM}
#define COUNT(a)        ((int)(sizeof(a) / sizeof((a)[0])))

static void show(ui_form_t *f)
{
    f->track = -1;
    ui_form_draw(f);
}

/* ---- Display -------------------------------------------------------------------------- */

enum { D_LABEL = 1, D_MONO, D_COLOR, D_LARGE, D_WHAT, D_RULE, D_SAMPLE, D_DONE };

static ui_widget_t s_disp_w[] = {
    {D_LABEL, UI_LABEL, UI_F_RIGHT, {4, 24, 60, 18}, "Colors:", &ui_font_bold, 0, NULL},
    {D_MONO, UI_PUSH, 0, {70, 24, 56, 18}, "Mono", NULL, 1, NULL},
    {D_COLOR, UI_PUSH, 0, {125, 24, 56, 18}, "Color", NULL, 1, NULL},
    {D_LARGE, UI_CHECK, 0, {6, 50, 110, 16}, "Large text", NULL, 0, NULL},
    {D_WHAT, UI_LABEL, 0, {22, 68, 212, 24},
     "For what you read and write: memos, lists, mail, books.", &ui_font_small, 0, NULL, UI_A_WIDE,
     UI_S_LABEL_WRAP},
    {D_RULE, UI_LABEL, 0, {6, 104, 228, 12}, "Preview", &ui_font_small, 0, NULL,
     UI_A_WIDE, UI_S_LABEL_RULE},
    {D_SAMPLE, UI_LABEL, 0, {12, 124, 216, 80},
     "Bread, milk and eggs. Ring Ana about the tent.", NULL, 0,
     NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    DONE_WIDGET(D_DONE),
};
static ui_form_t s_disp = {.title = "Display", .widgets = s_disp_w, .count = COUNT(s_disp_w)};

static void display_show(void)
{
    bool color = ui_theme_is_color(), can = hal_lcd_info()->color;
    s_disp_w[0].flags = (uint8_t)(UI_F_RIGHT | (can ? 0 : UI_F_HIDDEN));
    s_disp_w[1].flags = (uint8_t)((color ? 0 : UI_F_ON) | (can ? 0 : UI_F_HIDDEN));
    s_disp_w[2].flags = (uint8_t)((color ? UI_F_ON : 0) | (can ? 0 : UI_F_HIDDEN));
    s_disp_w[3].flags = ui_text_large() ? UI_F_ON : 0;
    s_disp_w[3].r.y = can ? 50 : 24; /* a black-and-white screen: no choice to offer */
    s_disp_w[4].r.y = can ? 68 : 42;
    s_disp_w[6].font = ui_font_body();
    show(&s_disp);
}

static void display_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        display_show();
    } else if (!ui_form_handle(&s_disp, e) && e->type == EVT_CTL_SELECT) {
        if (e->ctl.id == D_MONO || e->ctl.id == D_COLOR) {
            cfg_set_bool("display.color", e->ctl.id == D_COLOR);
            cfg_save();
            ui_theme_set_color(e->ctl.id == D_COLOR); /* posts EVT_REDRAW */
        } else if (e->ctl.id == D_LARGE) {
            cfg_set_bool("display.large_text", e->ctl.value != 0);
            cfg_save();
            ui_text_set_large(e->ctl.value != 0); /* posts EVT_REDRAW */
        } else if (e->ctl.id == D_DONE) {
            os_switch_app(&settings_app);
        }
    }
}

/* ---- Comfort (ui/theme.h) --------------------------------------------------------------- */

enum {
    C_BOLD = 1, C_BOLD_WHAT, C_BIG, C_BIG_WHAT, C_LEFT, C_LEFT_WHAT, C_READER_L, C_READER, C_READER_WHAT,
    C_DONE
};

/* The screen reader: off, on, or touch to hear (a pen's only). */
static const char *const s_reader_items[] = {"Off", "On", "Touch to hear"};
static ui_list_t s_reader_list = {s_reader_items, 3, 0, 0, NULL};

static ui_widget_t s_comf_w[] = {
    {C_BOLD, UI_CHECK, 0, {6, 24, 150, 16}, "Bold text", NULL, 0, NULL},
    {C_BOLD_WHAT, UI_LABEL, 0, {22, 42, 212, 24}, "Thicker letters that are easier to read.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {C_BIG, UI_CHECK, 0, {6, 72, 150, 16}, "Larger buttons", NULL, 0, NULL},
    {C_BIG_WHAT, UI_LABEL, 0, {22, 90, 212, 24},
     "Bigger check boxes, and taps just outside a button still count.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {C_LEFT, UI_CHECK, 0, {6, 120, 150, 16}, "Left-handed", NULL, 0, NULL},
    {C_LEFT_WHAT, UI_LABEL, 0, {22, 138, 212, 24},
     "Moves scroll bars to the left and swaps the writing area's buttons.", &ui_font_small, 0, NULL,
     UI_A_WIDE, UI_S_LABEL_WRAP},
    {C_READER_L, UI_LABEL, 0, {6, 168, 112, 16}, "Screen reader:", &ui_font_bold, 0, NULL},
    {C_READER, UI_POPUP, 0, {118, 168, 116, 16}, "", NULL, 0, &s_reader_list},
    {C_READER_WHAT, UI_LABEL, 0, {22, 186, 212, 24},
     "Says what you select or tap aloud, in the voice chosen in Voices.", &ui_font_small, 0, NULL,
     UI_A_WIDE, UI_S_LABEL_WRAP},
    DONE_WIDGET(C_DONE),
};
static ui_form_t s_comf = {.title = "Comfort", .widgets = s_comf_w, .count = COUNT(s_comf_w)};

static void comfort_show(void)
{
    s_comf_w[0].flags = ui_bold_text() ? UI_F_ON : 0;
    s_comf_w[2].flags = ui_big_taps() ? UI_F_ON : 0;
    s_comf_w[4].flags = ui_left_handed() ? UI_F_ON : 0;
    bool pen = hal_keypad() != HAL_KEYPAD_PHONE;
    s_reader_list.count = pen ? 3 : 2; /* touch to hear needs a pen */
    s_reader_list.sel = (int16_t)(!screenrd_on() ? 0 : screenrd_touch() && pen ? 2 : 1);
    s_comf_w[7].text = s_reader_items[s_reader_list.sel];
    s_comf_w[8].text = s_reader_list.sel == 2 ? "Tap once to hear what is there, twice to use it."
                                              : "Says what you select or tap aloud, in the voice chosen in Voices.";
    for (int i = 2; i < 6 && !pen; i++) {
        s_comf_w[i].flags = UI_F_HIDDEN; /* only for a pen */
    }
    for (int i = 6; i < 9; i++) {
        s_comf_w[i].r.y = (int16_t)((i == 8 ? 186 : 168) - (pen ? 0 : 96)); /* below what a phone shows */
    }
    show(&s_comf);
}

static void comfort_handle(const evt_t *e)
{
    if (e->type == EVT_POPUP_SELECT && e->ctl.id == C_READER) {
        ui_form_handle(&s_comf, e);
        int v = e->ctl.value;
        if (v >= 0) {
            cfg_set_bool("access.reader", v > 0);
            cfg_set_bool("access.reader_touch", v == 2);
            cfg_save();
            screenrd_set_touch(v == 2);
            screenrd_set(v > 0);
            comfort_show();
            if (v > 0) {
                ui_say_widget(&s_comf, ui_form_get(&s_comf, C_READER)); /* heard from now on */
            }
        }
    } else if (e->type == EVT_REDRAW) {
        comfort_show();
    } else if (!ui_form_handle(&s_comf, e) && e->type == EVT_CTL_SELECT) {
        static const char *const keys[] = {[C_BOLD] = "display.bold", [C_BIG] = "display.big",
                                           [C_LEFT] = "display.left"};
        if (e->ctl.id == C_BOLD || e->ctl.id == C_BIG || e->ctl.id == C_LEFT) {
            cfg_set_bool(keys[e->ctl.id], e->ctl.value != 0);
            cfg_save();
            ui_comfort_set(cfg_get_bool("display.bold", false), cfg_get_bool("display.big", false),
                           cfg_get_bool("display.left", false)); /* posts EVT_REDRAW */
        } else if (e->ctl.id == C_DONE) {
            os_switch_app(&settings_app);
        }
    }
}

/* ---- When Closed (a phone's lid; os/os.c closed_sleeps, os/lid.c, os/torch.c) ------------- */

enum {
    W_LABEL = 1, W_SLEEP, W_DOZE, W_HOW, W_SCREEN, W_SCREEN_WHAT, W_KEY, W_KEY_WHAT, W_RULE,
    W_BRIGHT, W_LOW, W_MED, W_HIGH, W_HOLD, W_LIGHT, W_L_OFF, W_L_NIGHT, W_L_ALWAYS, W_DONE
};

static ui_widget_t s_closed_w[] = {
    {W_LABEL, UI_LABEL, UI_F_RIGHT, {4, 22, 94, 18}, "When closed:", &ui_font_bold, 0, NULL},
    {W_SLEEP, UI_PUSH, 0, {104, 22, 60, 18}, "Sleep", NULL, 2, NULL},
    {W_DOZE, UI_PUSH, 0, {163, 22, 60, 18}, "Doze", NULL, 2, NULL},
    {W_HOW, UI_LABEL, 0, {6, 44, 228, 36}, "", &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {W_SCREEN, UI_CHECK, 0, {6, 84, 200, 16}, "Small screen on", NULL, 0, NULL},
    {W_SCREEN_WHAT, UI_LABEL, 0, {22, 102, 212, 24},
     "Shows the time, date and notifications. When off, only calls appear.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {W_KEY, UI_CHECK, 0, {6, 130, 200, 16}, "Show with side key", NULL, 0, NULL},
    {W_KEY_WHAT, UI_LABEL, 0, {22, 148, 212, 12}, "Shows for 10 seconds when off.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {W_RULE, UI_LABEL, 0, {6, 166, 228, 12}, "Flashlight", &ui_font_small, 0, NULL, UI_A_WIDE,
     UI_S_LABEL_RULE},
    {W_BRIGHT, UI_LABEL, UI_F_RIGHT, {4, 182, 76, 18}, "Brightness:", &ui_font_bold, 0, NULL},
    {W_LOW, UI_PUSH, 0, {86, 182, 48, 18}, "Low", NULL, 3, NULL},
    {W_MED, UI_PUSH, 0, {133, 182, 56, 18}, "Medium", NULL, 3, NULL},
    {W_HIGH, UI_PUSH, 0, {188, 182, 46, 18}, "High", NULL, 3, NULL},
    {W_HOLD, UI_LABEL, 0, {6, 204, 228, 24},
     "When closed, hold a side key for 1 second to turn it on or off.", &ui_font_small, 0, NULL,
     UI_A_WIDE, UI_S_LABEL_WRAP},
    /* the lid screen's front light (hal_lid_light_present), in the place of W_KEY_WHAT */
    {W_LIGHT, UI_LABEL, UI_F_RIGHT, {4, 147, 76, 18}, "Lid light:", &ui_font_bold, 0, NULL},
    {W_L_OFF, UI_PUSH, 0, {86, 147, 40, 18}, "Off", NULL, 4, NULL},
    {W_L_NIGHT, UI_PUSH, 0, {125, 147, 60, 18}, "At night", NULL, 4, NULL},
    {W_L_ALWAYS, UI_PUSH, 0, {184, 147, 50, 18}, "Always", NULL, 4, NULL},
    DONE_WIDGET(W_DONE),
};
static ui_form_t s_closed = {.title = "When Closed", .widgets = s_closed_w, .count = COUNT(s_closed_w)};

static void closed_show(void)
{
    bool sleep = cfg_get_bool("lid.sleep", true), screen = cfg_get_bool("lid.screen", true);
    s_closed_w[1].flags = sleep ? UI_F_ON : 0;
    s_closed_w[2].flags = sleep ? 0 : UI_F_ON;
    s_closed_w[3].text = sleep ? "Longest battery life. Wakes for calls, texts, the lid and side keys, and once a minute for the small screen's clock."
                               : "Ready instantly, but the battery lasts days instead of weeks.";
    s_closed_w[4].flags = screen ? UI_F_ON : 0;
    s_closed_w[6].flags = (uint8_t)((cfg_get_bool("lid.keywake", true) ? UI_F_ON : 0) |
                                    (screen ? UI_F_DISABLED : 0));
    bool lit = hal_lid_light_present(); /* then "for 10 seconds" goes into the check box */
    s_closed_w[W_KEY - 1].text = lit ? "Show with side key (10 s)" : "Show with side key";
    s_closed_w[W_KEY_WHAT - 1].flags = lit ? UI_F_HIDDEN : 0;
    int mode = cfg_get_int("lid.light", 1);
    for (int i = W_LIGHT; i <= W_L_ALWAYS; i++) {
        s_closed_w[i - 1].flags = lit ? 0 : UI_F_HIDDEN;
    }
    if (lit) {
        s_closed_w[W_LIGHT - 1].flags = UI_F_RIGHT;
        s_closed_w[W_L_OFF - 1 + (mode < 0 ? 0 : mode > 2 ? 2 : mode)].flags = UI_F_ON;
    }
    bool torch = torch_present();
    for (int i = 8; i < 14; i++) {
        s_closed_w[i].flags = torch ? 0 : UI_F_HIDDEN;
    }
    if (torch) {
        s_closed_w[9].flags = UI_F_RIGHT;
        s_closed_w[9 + torch_level()].flags = UI_F_ON;
    }
    show(&s_closed);
}

static void closed_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        closed_show();
    } else if (!ui_form_handle(&s_closed, e) && e->type == EVT_CTL_SELECT) {
        switch (e->ctl.id) {
        case W_SLEEP:
        case W_DOZE:
            cfg_set_bool("lid.sleep", e->ctl.id == W_SLEEP);
            break;
        case W_SCREEN:
            cfg_set_bool("lid.screen", e->ctl.value != 0);
            break;
        case W_KEY:
            cfg_set_bool("lid.keywake", e->ctl.value != 0);
            break;
        case W_LOW:
        case W_MED:
        case W_HIGH:
            torch_set_level(e->ctl.id - W_LOW + 1);
            break;
        case W_L_OFF:
        case W_L_NIGHT:
        case W_L_ALWAYS:
            cfg_set_int("lid.light", e->ctl.id - W_L_OFF);
            break;
        case W_DONE:
            os_switch_app(&settings_app);
            return;
        default:
            return;
        }
        cfg_save();
        closed_show();
    }
}

const os_app_t closed_app = {
    .name = "setclosed",
    .title = "When Closed",
    .start = closed_show,
    .handle = closed_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};

/* ---- Speak Aloud (os/announce.h) ------------------------------------------------------ */

enum { S_TIME = 1, S_TIME_WHAT, S_MSGS, S_MSGS_WHAT, S_REMIND, S_REMIND_WHAT, S_NOTE, S_DONE };

static ui_widget_t s_speak_w[] = {
    {S_TIME, UI_CHECK, 0, {6, 24, 200, 16}, "Say the time", NULL, 0, NULL},
    {S_TIME_WHAT, UI_LABEL, 0, {22, 42, 212, 24}, "Hold Volume down for a second to hear the time and date.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {S_MSGS, UI_CHECK, 0, {6, 72, 200, 16}, "Read messages aloud", NULL, 0, NULL},
    {S_MSGS_WHAT, UI_LABEL, 0, {22, 90, 212, 24},
     "Reads new texts as they arrive, and says who new email is from.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {S_REMIND, UI_CHECK, 0, {6, 120, 200, 16}, "Read alarms aloud", NULL, 0, NULL},
    {S_REMIND_WHAT, UI_LABEL, 0, {22, 138, 212, 24},
     "Says an alarm's, event's or reminder's name before it rings.", &ui_font_small, 0, NULL,
     UI_A_WIDE, UI_S_LABEL_WRAP},
    {S_NOTE, UI_LABEL, 0, {6, 172, 228, 36},
     "Uses the voice chosen in Voices, while the screen is on. Texts aren't read while the device is locked.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    DONE_WIDGET(S_DONE),
};
static ui_form_t s_speak = {.title = "Speak Aloud", .widgets = s_speak_w, .count = COUNT(s_speak_w)};

static void speak_show(void)
{
    ui_form_get(&s_speak, S_TIME)->flags = announce_time_on() ? UI_F_ON : 0;
    ui_form_get(&s_speak, S_MSGS)->flags = announce_msgs_on() ? UI_F_ON : 0;
    ui_form_get(&s_speak, S_REMIND)->flags = announce_remind_on() ? UI_F_ON : 0;
    show(&s_speak);
}

static void speak_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        speak_show();
    } else if (!ui_form_handle(&s_speak, e) && e->type == EVT_CTL_SELECT) {
        if (e->ctl.id == S_DONE) {
            os_switch_app(&voices_app); /* (its page opens from Voices) */
            return;
        }
        bool on = e->ctl.value != 0;
        announce_set(e->ctl.id == S_TIME ? on : announce_time_on(),
                     e->ctl.id == S_MSGS ? on : announce_msgs_on(),
                     e->ctl.id == S_REMIND ? on : announce_remind_on());
    }
}

const os_app_t speak_app = {
    .name = "setspeak",
    .title = "Speak Aloud",
    .start = speak_show,
    .handle = speak_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};

const os_app_t comfort_app = {
    .name = "setcomfort",
    .title = "Comfort",
    .start = comfort_show,
    .handle = comfort_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};

const os_app_t display_app = {
    .name = "setdisplay",
    .title = "Display",
    .start = display_show,
    .handle = display_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};

/* ---- Date and Time ------------------------------------------------------------------ */

enum {
    T_CLOCK_L = 1, T_H12, T_H24, T_DATE_L, T_DATE, T_WEEK_L, T_WEEK, T_RULE, T_LOOK, T_SET, T_DONE
};

static char s_h12[12], s_h24[12], s_dates[DT_ORDERS][16], s_look[2][40], s_look_all[84];
static const char *s_date_items[DT_ORDERS] = {s_dates[0], s_dates[1], s_dates[2], s_dates[3]};
static const char *const s_week_items[] = {"Sunday", "Monday", "Saturday"};
static const uint8_t k_week[] = {0, 1, 6};
static ui_list_t s_date_list = {s_date_items, DT_ORDERS, 0, 0, NULL};
static ui_list_t s_week_list = {s_week_items, 3, 0, 0, NULL};

static ui_widget_t s_time_w[] = {
    {T_CLOCK_L, UI_LABEL, UI_F_RIGHT, {4, 24, 84, 18}, "Clock:", &ui_font_bold, 0, NULL},
    {T_H12, UI_PUSH, 0, {96, 24, 62, 18}, s_h12, NULL, 1, NULL},
    {T_H24, UI_PUSH, 0, {157, 24, 62, 18}, s_h24, NULL, 1, NULL},
    {T_DATE_L, UI_LABEL, UI_F_RIGHT, {4, 50, 84, 16}, "Dates:", &ui_font_bold, 0, NULL},
    {T_DATE, UI_POPUP, 0, {94, 50, 130, 16}, "", NULL, 0, &s_date_list},
    {T_WEEK_L, UI_LABEL, UI_F_RIGHT, {4, 74, 84, 16}, "Week starts:", &ui_font_bold, 0, NULL},
    {T_WEEK, UI_POPUP, 0, {94, 74, 130, 16}, "", NULL, 0, &s_week_list},
    {T_RULE, UI_LABEL, 0, {6, 104, 228, 12}, "Preview", &ui_font_small, 0, NULL,
     UI_A_WIDE, UI_S_LABEL_RULE},
    {T_LOOK, UI_LABEL, UI_F_CENTER, {6, 124, 228, 40}, s_look_all, &ui_font_bold, 0, NULL,
     UI_A_WIDE, UI_S_LABEL_WRAP},
    {T_SET, UI_BUTTON, 0, {6, 184, 84, 18}, "Set Clock...", NULL, 0, NULL},
    DONE_WIDGET(T_DONE),
};
static ui_form_t s_time = {.title = "Date and Time", .widgets = s_time_w,
                           .count = COUNT(s_time_w)};

static void style_sync(void)
{
    bool h24 = cfg_get_bool("clock.h24", false);
    int order = (int)cfg_get_int("clock.date", DT_MDY), week = (int)cfg_get_int("clock.week", 0);
    dt_t t;
    dt_from_secs(tz_now(), &t);
    /* The choices, each written its own way: today's date, an afternoon hour. */
    for (int i = 0; i < DT_ORDERS; i++) {
        dt_set_style(h24, i, week);
        dt_format_date_short(t.year, t.month, t.day, s_dates[i], sizeof(s_dates[i]));
    }
    dt_set_style(false, order, week);
    dt_format_time(13, 0, s_h12, sizeof(s_h12));
    dt_set_style(true, order, week);
    dt_format_time(13, 0, s_h24, sizeof(s_h24));
    dt_set_style(h24, order, week); /* as it is */

    s_time_w[1].flags = h24 ? 0 : UI_F_ON;
    s_time_w[2].flags = h24 ? UI_F_ON : 0;
    s_date_list.sel = (int16_t)dt_order();
    s_time_w[4].text = s_date_items[dt_order()];
    s_week_list.sel = 0;
    for (int i = 0; i < 3; i++) {
        s_week_list.sel = k_week[i] == dt_week_start() ? (int16_t)i : s_week_list.sel;
    }
    s_time_w[6].text = s_week_items[s_week_list.sel];
    dt_format_date_full(t.year, t.month, t.day, s_look[0], sizeof(s_look[0]));
    dt_format_time(t.hour, t.min, s_look[1], sizeof(s_look[1]));
    snprintf(s_look_all, sizeof(s_look_all), "%s\n%s", s_look[0], s_look[1]);
}

static void datetime_show(void)
{
    style_sync();
    show(&s_time);
}

static void datetime_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        datetime_show();
        return;
    }
    if (ui_form_handle(&s_time, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id == T_DONE) {
        os_switch_app(&settings_app);
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id == T_SET) {
        clock_open_set();
        return;
    }
    if (e->type == EVT_CTL_SELECT && (e->ctl.id == T_H12 || e->ctl.id == T_H24)) {
        cfg_set_bool("clock.h24", e->ctl.id == T_H24);
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == T_DATE && e->ctl.value >= 0) {
        cfg_set_int("clock.date", e->ctl.value);
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == T_WEEK && e->ctl.value >= 0 &&
               e->ctl.value < 3) {
        cfg_set_int("clock.week", k_week[e->ctl.value]);
    } else {
        return;
    }
    datetime_show(); /* saved when the page closes */
}

const os_app_t datetime_app = {
    .name = "setdates",
    .title = "Date and Time",
    .start = datetime_show,
    .handle = datetime_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};

/* ---- Buttons -------------------------------------------------------------------------- */

#define KEYS 4
static const char *const k_key_cfg[KEYS] = {"key.app1", "key.app2", "key.app3", "key.app4"};
static const evt_key_t k_keys[KEYS] = {KEY_APP1, KEY_APP2, KEY_APP3, KEY_APP4};

const os_app_t *set_key_choice(evt_key_t key)
{
    for (int i = 0; i < KEYS; i++) {
        if (k_keys[i] == key) {
            const char *name = cfg_get_str(k_key_cfg[i], "");
            return name[0] ? apps_find(name) : NULL; /* a deleted card app: as it came */
        }
    }
    return NULL;
}

bool set_keys_changed(void)
{
    for (int i = 0; i < KEYS; i++) {
        const os_app_t *a = set_key_choice(k_keys[i]);
        if (a && a != os_key_app_default(k_keys[i])) {
            return true;
        }
    }
    return false;
}

enum { B_WHAT = 1, B_L0, B_0 = B_L0 + KEYS, B_DONE = B_0 + KEYS, B_BACK };

#define KEY_ROW(i, text)                                                                          \
    {B_L0 + (i), UI_LABEL, UI_F_RIGHT, {4, (int16_t)(54 + (i) * 28), 70, 18}, text,               \
     &ui_font_bold, 0, NULL},                                                                     \
    {B_0 + (i), UI_BUTTON, 0, {82, (int16_t)(54 + (i) * 28), 146, 18}, "", NULL, 0, NULL}

static ui_widget_t s_key_w[] = {
    {B_WHAT, UI_LABEL, 0, {6, 20, 228, 32}, "Choose what each app button opens, from left to right.",
     NULL, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    KEY_ROW(0, "Button 1:"),
    KEY_ROW(1, "Button 2:"),
    KEY_ROW(2, "Button 3:"),
    KEY_ROW(3, "Button 4:"),
    DONE_WIDGET(B_DONE),
    {B_BACK, UI_BUTTON, 0, {56, 218, 94, 16}, "Reset", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_key = {.title = "Buttons", .widgets = s_key_w, .count = COUNT(s_key_w)};

static void buttons_show(void)
{
    for (int i = 0; i < KEYS; i++) {
        const os_app_t *a = set_key_choice(k_keys[i]);
        if (!os_key_app_default(k_keys[i])) { /* a phone has three */
            ui_form_get(&s_key, (uint16_t)(B_0 + i))->flags |= UI_F_HIDDEN;
            ui_form_get(&s_key, (uint16_t)(B_L0 + i))->flags |= UI_F_HIDDEN;
            continue;
        }
        a = a ? a : os_key_app_default(k_keys[i]);
        ui_form_get(&s_key, (uint16_t)(B_0 + i))->text = a ? a->title : "None";
    }
    ui_form_get(&s_key, B_BACK)->flags = set_keys_changed() ? 0 : UI_F_HIDDEN;
    show(&s_key);
}

#define PICK_MAX 160
static const os_app_t **s_pick; /* every app there is, A-Z (app heap) */
static uint8_t *s_pick_row;
static int s_picks;

static int pick_fill(void *ctx, const char *text, const char **items, int max, bool *more)
{
    (void)ctx;
    int n = 0;
    for (int i = 0; i < s_picks; i++) {
        if (ui_find_words(s_pick[i]->title, text)) {
            if (n == max) {
                *more = true;
                break;
            }
            s_pick_row[n] = (uint8_t)i;
            items[n++] = s_pick[i]->title;
        }
    }
    return n;
}

static void add_pick(const os_app_t *a)
{
    if ((a->flags & OS_APP_HIDDEN) || s_picks == PICK_MAX) {
        return;
    }
    int k = s_picks++;
    for (; k > 0 && ui_str_collate(s_pick[k - 1]->title, a->title) > 0; k--) {
        s_pick[k] = s_pick[k - 1];
    }
    s_pick[k] = a;
}

static void choose_key(int i)
{
    size_t mark = os_app_heap_mark();
    const char **items = os_app_alloc(PICK_MAX * sizeof(*items));
    s_pick = os_app_alloc(PICK_MAX * sizeof(*s_pick));
    s_pick_row = os_app_alloc_raw(PICK_MAX);
    char typed[24] = "";
    s_picks = 0;
    if (!items || !s_pick || !s_pick_row) {
        os_app_heap_release(mark);
        return;
    }
    for (int k = 0; k < apps_builtin_count; k++) {
        add_pick(apps_builtin[k]);
    }
    pkg_refresh();
    for (int k = 0; k < pkg_count(); k++) {
        add_pick(&pkg_get(k)->app);
    }
    char title[24];
    snprintf(title, sizeof(title), tr("Button %d"), i + 1);
    int row = ui_choose_find(title, "Search apps", items, PICK_MAX, pick_fill, NULL, NULL, typed,
                             sizeof(typed));
    const os_app_t *a = row < 0 ? NULL : s_pick[s_pick_row[row]];
    os_app_heap_release(mark);
    if (!a) {
        return;
    }
    if (a == os_key_app_default(k_keys[i])) {
        cfg_forget(k_key_cfg[i]);
    } else if (!cfg_set_str(k_key_cfg[i], a->name)) {
        ui_alert(UI_ALERT_ERROR, "Buttons", "This app can't be assigned to a button.", "OK");
    }
    cfg_save();
}

static void buttons_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        buttons_show();
        return;
    }
    if (ui_form_handle(&s_key, e) || e->type != EVT_CTL_SELECT) {
        return;
    }
    if (e->ctl.id >= B_0 && e->ctl.id < B_0 + KEYS) {
        choose_key(e->ctl.id - B_0);
        buttons_show();
    } else if (e->ctl.id == B_BACK) {
        cfg_forget("key.app");
        cfg_save();
        buttons_show();
    } else if (e->ctl.id == B_DONE) {
        os_switch_app(&settings_app);
    }
}

const os_app_t buttons_app = {
    .name = "setbuttons",
    .title = "Buttons",
    .start = buttons_show,
    .handle = buttons_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};

/* ---- About ---------------------------------------------------------------------------- */

#ifndef PDA_VERSION /* given by the firmware's build */
#define PDA_VERSION "simulator"
#endif

enum { A_NAME = 1, A_LIST, A_LAW, A_DONE };
static char s_about[5][64];
static const char *s_about_items[5] = {s_about[0], s_about[1], s_about[2], s_about[3], s_about[4]};
static ui_list_t s_about_list = {s_about_items, 5, -1, 0, NULL};

static ui_widget_t s_about_w[] = {
    {A_NAME, UI_LABEL, UI_F_CENTER, {4, 22, 232, 22}, "Almanac", &ui_font_large, 0, NULL,
     UI_A_WIDE},
    {A_LIST, UI_LIST, 0, {6, 52, 228, 82}, NULL, &ui_font_std, 0, &s_about_list, UI_A_WIDE,
     UI_S_LIST_DETAILS},
    {A_LAW, UI_LABEL, 0, {6, 146, 228, 60},
     "Free software, licensed under the GNU GPL version 3 or later, with additional permissions. Third-party parts keep their own licenses. Source code: github.com/BatteryJuice4/Almanac.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    DONE_WIDGET(A_DONE),
};
static ui_form_t s_about_f = {.title = "About", .widgets = s_about_w, .count = COUNT(s_about_w)};

/* "29.0 of 29.7 GB free" */
static void space_text(const char *volume, char *out, int cap)
{
    uint32_t total, left;
    if (!hal_fs_mounted(volume) || hal_fs_space(volume, &total, &left) < 0) {
        snprintf(out, (size_t)cap, "%s", strcmp(volume, "/sd") ? "Can't be read" : "None in");
        return;
    }
    if (total >= 1024 * 1024) {
        uint32_t t = (uint32_t)((uint64_t)total * 10 / (1024 * 1024));
        uint32_t l = (uint32_t)((uint64_t)left * 10 / (1024 * 1024));
        snprintf(out, (size_t)cap, tr("%lu.%lu of %lu.%lu GB free"), (unsigned long)(l / 10),
                 (unsigned long)(l % 10), (unsigned long)(t / 10), (unsigned long)(t % 10));
    } else {
        snprintf(out, (size_t)cap, tr("%lu of %lu MB free"), (unsigned long)(left / 1024),
                 (unsigned long)(total / 1024));
    }
}

static void about_show(void)
{
    char t[40];
    int pct = battery_percent();
    snprintf(s_about[0], sizeof(s_about[0]), tr("Version\t%s"), PDA_VERSION);
    snprintf(s_about[1], sizeof(s_about[1]), tr("API level\t%d"), PDA_API_REVISION);
    space_text("/sd", t, sizeof(t));
    snprintf(s_about[2], sizeof(s_about[2]), tr("SD card\t%s"), t);
    space_text("/flash", t, sizeof(t));
    snprintf(s_about[3], sizeof(s_about[3]), tr("Internal\t%s"), t);
    if (pct >= 0) {
        snprintf(s_about[4], sizeof(s_about[4]), tr("Battery\t%d%%"), pct);
    } else {
        snprintf(s_about[4], sizeof(s_about[4]), "%s", tr("Battery\tUnknown"));
    }
    show(&s_about_f);
}

static void about_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW || e->type == EVT_POWER) {
        about_show();
    } else if (!ui_form_handle(&s_about_f, e) && e->type == EVT_CTL_SELECT &&
               e->ctl.id == A_DONE) {
        os_switch_app(&settings_app);
    }
}

const os_app_t about_app = {
    .name = "about",
    .title = "About",
    .start = about_show,
    .handle = about_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};

/* ---- Reset ---------------------------------------------------------------------------- */

static void r_display(void) { cfg_forget("display."); }
static void r_sounds(void)
{
    snd_set_dnd(false); /* the silkscreen's mark goes too */
    cfg_forget("sound.");
    alertsnd_reset_dnd(); /* each app's Do Not Disturb choice back to its first */
}
static void r_notify(void)
{
    notify_set_reset();
    alertsnd_reset_apps(); /* each app's sound back to its own */
}
static void r_dates(void)
{
    cfg_forget("clock.h24");
    cfg_forget("clock.date");
    cfg_forget("clock.week");
}
static void r_words(void) { words_set_settings(WORDS_DEFAULT); }
static void r_power(void)
{
    cfg_forget("power.");
    cfg_forget("nfc.wake");
    cfg_forget("backup.on");
    wxwatch_set_enabled(false);
}
static void r_buttons(void) { cfg_forget("key.app"); }

static const struct {
    const char *name;
    void (*fn)(void);
} k_resets[] = {
    {"Display", r_display},       {"Sounds", r_sounds}, {"Notifications", r_notify},
    {"Date and Time", r_dates}, {"Words", r_words},   {"Power", r_power},
    {"Buttons", r_buttons},       {"All of the above", NULL},
};

enum { R_WHAT = 1, R_LIST, R_KEEP, R_DONE, R_RESTART };
static const char *s_reset_items[COUNT(k_resets)];
static ui_list_t s_reset_list = {s_reset_items, COUNT(k_resets), -1, 0, NULL};
static ui_widget_t s_reset_w[] = {
    {R_WHAT, UI_LABEL, 0, {6, 20, 228, 14}, "Reset to default:", &ui_font_bold, 0, NULL},
    {R_LIST, UI_LIST, 0, {6, 38, 228, 8 * 16 + 2}, NULL, NULL, 0, &s_reset_list, UI_A_WIDE},
    {R_KEEP, UI_LABEL, 0, {6, 173, 228, 40},
     "Your records are kept, along with the time zone, languages, networks, paired devices and password.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    DONE_WIDGET(R_DONE),
    {R_RESTART, UI_BUTTON, 0, {56, 218, 64, 16}, "Restart...", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_reset = {.title = "Reset", .widgets = s_reset_w, .count = COUNT(s_reset_w)};

static void reset_show(void)
{
    for (int i = 0; i < COUNT(k_resets); i++) {
        s_reset_items[i] = k_resets[i].name;
    }
    s_reset_list.sel = -1;
    show(&s_reset);
}

static void do_reset(int i)
{
    char msg[80];
    bool all = !k_resets[i].fn;
    if (all) {
        snprintf(msg, sizeof(msg), "%s", tr("Reset all of these to default?"));
    } else {
        snprintf(msg, sizeof(msg), tr("Reset %s to default?"), tr(k_resets[i].name));
    }
    if (ui_alert(UI_ALERT_CONFIRM, "Reset", msg, "Reset|Cancel") != 0) {
        return;
    }
    for (int k = 0; k < COUNT(k_resets); k++) {
        if (k_resets[k].fn && (all || k == i)) {
            k_resets[k].fn();
        }
    }
    cfg_save();
    os_apply_style();
}

static void reset_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        reset_show();
        return;
    }
    if (ui_form_handle(&s_reset, e)) {
        return;
    }
    if (e->type == EVT_LST_SELECT && e->ctl.value >= 0 && e->ctl.value < COUNT(k_resets)) {
        do_reset(e->ctl.value);
        reset_show();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == R_DONE) {
        os_switch_app(&settings_app);
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == R_RESTART) {
        /* os/safe.h: safe mode starts without card apps, to find one that causes trouble */
        int k = safe_on() ? ui_alert(UI_ALERT_CONFIRM, "Restart",
                                     "Restart and leave safe mode?", "Restart|Cancel")
                          : ui_alert(UI_ALERT_CONFIRM, "Restart",
                                     "Restart in safe mode? Card apps and their background tasks and reminders stay off until the next restart.",
                                     "Restart|Safe Mode|Cancel");
        if (k == 0 || (k == 1 && !safe_on())) {
            safe_restart(k == 1);
        }
    }
}

const os_app_t reset_app = {
    .name = "reset",
    .title = "Reset",
    .start = reset_show,
    .handle = reset_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
