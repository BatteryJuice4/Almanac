/*
 * welcome.c — see welcome.h. Five short pages with Back and Next; every answer is saved as it
 * is given, by the same code as its Settings page, so leaving early loses nothing. Skip on
 * the first page ends it.
 */
#include "apps/welcome/welcome.h"

#include <stdio.h>
#include <string.h>

#include "apps/security/security.h"
#include "apps/settings/settings.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/lang.h"
#include "os/lock.h"
#include "os/pkg.h"
#include "os/priv.h"
#include "os/tr.h"
#include "os/tz.h"
#include "pda.h"
#include "ui/form.h"
#include "ui/silk.h"
#include "ui/pick.h"
#include "ui/stroke.h"

#define DUE "welcome.due"

enum { P_HELLO, P_TIME, P_WRITE, P_PASSWORD, P_AROUND, PAGES };

enum {
    ID_HEAD = 1, ID_TEXT, ID_BACK, ID_NEXT, ID_SKIP, ID_DOTS,
    ID_LANG_L, ID_LANG,
    ID_CITY_L, ID_CITY, ID_DATE_L, ID_DATE, ID_TIME_L, ID_TIME, ID_H12, ID_H24, ID_STYLE_L,
    ID_TRY, ID_CHART,
    ID_PASSWORD, ID_LOCK,
};

static int s_page;
static char s_lang[40], s_city[40], s_date[24], s_time[16], s_try[60], s_dots[26];
static ui_field_t s_try_field = {.buf = s_try, .cap = sizeof(s_try), .multiline = true,
                                 .editable = true, .hint = "Try it here", .no_words = true};

static const char *const k_head[PAGES] = {"Welcome to Almanac", "Place and Time", "Writing",
                                          "A Password", "Getting Around"};
static const char *const k_text[PAGES] = {
    "A few questions, and the device is ready. Everything can be changed later in Settings.",
    "Choose a city near you, so that the clock follows its summer time.",
    "Write one letter after another in the box below the screen: small letters on its left "
    "side, numbers on its right. Or tap abc there for a keyboard.",
    "Records marked Private can be hidden until you give the password. The device can also ask "
    "for it whenever it is turned on. You can leave this out.",
    "House: your apps. Type a name there to find one.\n"
    "Menu: what the app can do, and its Help.\n"
    "Magnifier: looks in everything you wrote.\n\n"
    "Hold an app's icon, or a row of a list, for more.",
};

static const int16_t k_text_h[PAGES] = {48, 32, 64, 80, 144};

static ui_widget_t s_w[] = {
    {ID_HEAD, UI_LABEL, 0, {8, 24, 224, 20}, "", &ui_font_large, 0, NULL, UI_A_WIDE},
    {ID_TEXT, UI_LABEL, 0, {8, 48, 224, 130}, "", &ui_font_std, 0, NULL, UI_A_WIDE,
     UI_S_LABEL_WRAP},
    {ID_BACK, UI_BUTTON, 0, {6, 216, 50, 18}, "Back", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_NEXT, UI_BUTTON, 0, {178, 216, 56, 18}, "Next", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT,
     UI_S_BUTTON_DEFAULT},
    {ID_SKIP, UI_BUTTON, 0, {6, 216, 50, 18}, "Skip", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_DOTS, UI_LABEL, UI_F_CENTER, {90, 218, 60, 16}, s_dots, NULL, 0, NULL,
     UI_A_BOTTOM | UI_A_HCENTER},
    {ID_LANG_L, UI_LABEL, UI_F_RIGHT, {8, 122, 72, 18}, "Language:", &ui_font_bold, 0, NULL},
    {ID_LANG, UI_BUTTON, 0, {86, 121, 146, 20}, s_lang, NULL, 0, NULL, UI_A_WIDE},
    {ID_CITY_L, UI_LABEL, UI_F_RIGHT, {8, 94, 60, 18}, "City:", &ui_font_bold, 0, NULL},
    {ID_CITY, UI_BUTTON, 0, {74, 93, 158, 20}, s_city, NULL, 0, NULL, UI_A_WIDE},
    {ID_DATE_L, UI_LABEL, UI_F_RIGHT, {8, 122, 60, 18}, "Date:", &ui_font_bold, 0, NULL},
    {ID_DATE, UI_BUTTON, 0, {74, 121, 158, 20}, s_date, NULL, 0, NULL, UI_A_WIDE},
    {ID_TIME_L, UI_LABEL, UI_F_RIGHT, {8, 150, 60, 18}, "Time:", &ui_font_bold, 0, NULL},
    {ID_TIME, UI_BUTTON, 0, {74, 149, 158, 20}, s_time, NULL, 0, NULL, UI_A_WIDE},
    {ID_H12, UI_PUSH, 0, {74, 177, 62, 18}, "1:00 pm", NULL, 1, NULL},
    {ID_H24, UI_PUSH, 0, {135, 177, 62, 18}, "13:00", NULL, 1, NULL},
    {ID_STYLE_L, UI_LABEL, UI_F_RIGHT, {8, 178, 60, 16}, "Clock:", &ui_font_bold, 0, NULL},
    {ID_TRY, UI_FIELD, 0, {8, 132, 224, 48}, NULL, NULL, 0, &s_try_field, UI_A_WIDE},
    {ID_CHART, UI_BUTTON, 0, {8, 188, 110, 18}, "Show the Letters", NULL, 0, NULL},
    {ID_PASSWORD, UI_BUTTON, 0, {8, 136, 120, 18}, "Set a Password...", NULL, 0, NULL},
    {ID_LOCK, UI_CHECK, 0, {8, 162, 224, 18}, "Ask for it when turned on", NULL, 0, NULL,
     UI_A_WIDE},
};
#define WIDGETS ((int)(sizeof(s_w) / sizeof(s_w[0])))

static ui_form_t s_form = {.title = "Welcome", .widgets = s_w, .count = WIDGETS};

static int page_of(int id)
{
    return id <= ID_DOTS ? -1 : id <= ID_LANG ? P_HELLO : id <= ID_STYLE_L ? P_TIME
           : id <= ID_CHART ? P_WRITE : P_PASSWORD;
}

static ui_widget_t *widget(int id)
{
    for (int i = 0; i < WIDGETS; i++) {
        if (s_w[i].id == id) {
            return &s_w[i];
        }
    }
    return &s_w[0];
}

static void flag(int id, unsigned f, bool on)
{
    ui_widget_t *w = widget(id);
    w->flags = (uint8_t)(on ? w->flags | f : w->flags & ~f);
}

bool welcome_needed(void)
{
    return cfg_fresh() || cfg_get_bool(DUE, false);
}

void welcome_postpone(void)
{
    cfg_set_bool(DUE, true);
}

/* The flip phone's (docs/phone.md): no writing area, no pen. */
static const char *page_text(int page)
{
    if (hal_keypad() == HAL_KEYPAD_PHONE && page == 2) {
        return "Press each letter's key once; * shows the next word it can be, Down all of "
               "them. Hold # to tap letter by letter. # alone changes capitals and numbers.";
    }
    if (hal_keypad() == HAL_KEYPAD_PHONE && page == PAGES - 1) {
        return "End: your apps. Type a name there to find one.\n"
               "Left key: what the app can do, and its Help.\n"
               "Right key: back, or Find from your apps.\n\n"
               "Hold OK on an app or a row for more. Hold End to turn off.";
    }
    return k_text[page];
}

static void show(void)
{
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    const lang_info_t *li = lang_user(tags) > 0 ? lang_info(tags[0]) : NULL;
    snprintf(s_lang, sizeof(s_lang), "%s", li ? li->name : "English");
    snprintf(s_city, sizeof(s_city), "%s",
             tz_device_chosen() ? tz_zones[tz_device_index()].name : tr("Choose..."));
    dt_t t;
    dt_from_secs(tz_now(), &t);
    dt_format_date_wday(t.year, t.month, t.day, s_date, sizeof(s_date));
    dt_format_time(t.hour, t.min, s_time, sizeof(s_time));
    snprintf(s_dots, sizeof(s_dots), "%d / %d", s_page + 1, PAGES);

    for (int i = 0; i < WIDGETS; i++) {
        int p = page_of(s_w[i].id);
        flag(s_w[i].id, UI_F_HIDDEN, p >= 0 && p != s_page);
    }
    flag(ID_CHART, UI_F_HIDDEN, s_page != 2 || hal_keypad() == HAL_KEYPAD_PHONE); /* the strokes */
    flag(ID_BACK, UI_F_HIDDEN, s_page == 0);
    flag(ID_SKIP, UI_F_HIDDEN, s_page != 0);
    flag(ID_H12, UI_F_ON, !dt_h24());
    flag(ID_H24, UI_F_ON, dt_h24());
    flag(ID_LOCK, UI_F_DISABLED, !priv_has_password());
    flag(ID_LOCK, UI_F_ON, lock_enabled());
    widget(ID_HEAD)->text = k_head[s_page];
    widget(ID_TEXT)->text = page_text(s_page);
    widget(ID_TEXT)->r.h = s_page == 2 && hal_keypad() == HAL_KEYPAD_PHONE ? 80 : k_text_h[s_page]; /* (a wrapped label is centered in its room) */
    widget(ID_NEXT)->text = s_page == PAGES - 1 ? "Start" : "Next";
    widget(ID_PASSWORD)->text = priv_has_password() ? "Change Password..." : "Set a Password...";
    s_form.focus = s_page == P_WRITE ? ID_TRY : 0;
    ui_form_draw(&s_form);
}

static void done(void)
{
    cfg_set_bool(DUE, false); /* (the settings file exists from now on) */
    cfg_save();
    os_switch_app(os_home());
}

static void choose_language(void)
{
    static const char *items[64];
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    int n = 0, sel = 0;
    lang_user(tags);
    for (; n < lang_known_count && n < 64; n++) {
        items[n] = lang_known[n].name;
        sel = !strcmp(lang_known[n].tag, tags[0]) ? n : sel;
    }
    int k = ui_choose("Language", items, n, sel);
    if (k < 0 || k == sel) {
        return;
    }
    const char *tag = lang_known[k].tag;
    const char *list[2] = {tag, "en"}; /* what an app does not have in it, in English */
    lang_user_set(list, strncmp(tag, "en", 2) ? 2 : 1);
    tr_refresh();
    ui_silk_draw();
    /* How most people who speak it write the time and dates; the next page shows them. */
    bool us = !strcmp(tag, "en") || !strcmp(tag, "en-US");
    bool dots = !strncmp(tag, "de", 2) || !strncmp(tag, "cs", 2) || !strncmp(tag, "pl", 2) ||
                !strncmp(tag, "ru", 2) || !strncmp(tag, "fi", 2) || !strncmp(tag, "da", 2) ||
                !strncmp(tag, "nb", 2) || !strncmp(tag, "uk", 2);
    cfg_set_bool("clock.h24", !us && strncmp(tag, "en", 2) != 0);
    cfg_set_int("clock.date", us ? DT_MDY : dots ? DT_DOTS : !strncmp(tag, "ja", 2) ? DT_ISO : DT_DMY);
    bool ja = !strncmp(tag, "ja", 2);
    cfg_set_int("clock.week", us || ja ? 0 : 1);
    dt_set_style(cfg_get_bool("clock.h24", false), (int)cfg_get_int("clock.date", DT_MDY),
                 (int)cfg_get_int("clock.week", 0));
    cfg_save();
    pkg_invalidate();
}

static void set_clock(bool date)
{
    dt_t t;
    dt_from_secs(tz_now(), &t);
    if (date) {
        int y = t.year, m = t.month, d = t.day;
        if (!ui_pick_date("Date", &y, &m, &d)) {
            return;
        }
        dt_from_secs(tz_now(), &t); /* it went on while the calendar was open */
        t.year = (int16_t)y;
        t.month = (int8_t)m;
        t.day = (int8_t)d;
    } else {
        int min = t.hour * 60 + t.min;
        if (!ui_pick_time_one("Time", &min, false)) {
            return;
        }
        t.hour = (int8_t)(min / 60);
        t.min = (int8_t)(min % 60);
        t.sec = 0;
    }
    hal_rtc_set(tz_utc(dt_to_secs(&t)));
    alarm_rearm_all();
}

static void welcome_start(void)
{
    if (cfg_fresh()) {
        welcome_postpone(); /* its first answers are saved before it is finished */
    }
    s_page = 0;
    s_try[0] = '\0';
    s_try_field.len = s_try_field.cursor = 0;
    s_try_field.no_words = hal_keypad() != HAL_KEYPAD_PHONE;
    show();
}

static void welcome_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        show();
        return;
    }
    if (ui_form_handle(&s_form, e) || e->type != EVT_CTL_SELECT) {
        return;
    }
    switch (e->ctl.id) {
    case ID_BACK:
        s_page--;
        break;
    case ID_NEXT:
        if (++s_page == PAGES) {
            s_page = PAGES - 1;
            done();
            return;
        }
        break;
    case ID_SKIP:
        done();
        return;
    case ID_LANG:
        choose_language();
        break;
    case ID_CITY:
        settings_pick_zone();
        break;
    case ID_DATE:
    case ID_TIME:
        set_clock(e->ctl.id == ID_DATE);
        break;
    case ID_H12:
    case ID_H24:
        cfg_set_bool("clock.h24", e->ctl.id == ID_H24);
        dt_set_style(e->ctl.id == ID_H24, dt_order(), dt_week_start());
        break;
    case ID_CHART:
        ui_stroke_help();
        break;
    case ID_PASSWORD:
        if (!priv_has_password() || priv_unlock()) {
            security_new_password();
        }
        break;
    case ID_LOCK:
        lock_set_enabled(e->ctl.value != 0);
        break;
    default:
        return;
    }
    show();
}

static void welcome_stop(void)
{
    if (welcome_needed()) { /* left with the Home button: it was seen */
        cfg_set_bool(DUE, false);
    }
    cfg_save();
}

const os_app_t welcome_app = {
    .name = "welcome",
    .title = "Welcome",
    .start = welcome_start,
    .handle = welcome_handle,
    .stop = welcome_stop,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
