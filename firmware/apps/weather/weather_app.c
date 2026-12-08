/*
 * weather_app — Weather: the current weather and the week's forecast from a web service
 * over Wi-Fi (docs/weather.md). The getting is os/weather.c; this is the screen.
 *
 * The place: the GPS module's position when it is in and has a fix (Preferences: "Use
 * the GPS module"), otherwise the default city (Preferences; the home city, the device's
 * time zone, unless another is chosen). The popup above the forecast shows another city
 * for now. The first time it opens it asks which service to use.
 *
 * Opening asks for a new forecast if the one shown is older than half an hour (MET
 * Norway's is only asked again after it expires, as its terms ask); Refresh asks now.
 */
#include "apps/weather/weather_app.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/weather/wx_icons.h"
#include "hal.h"
#include "os/dt.h"
#include "os/exp.h"
#include "os/gps.h"
#include "os/os.h"
#include "os/tz.h"
#include "os/weather.h"
#include "os/wx_city.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/form.h"
#include "pda.h"

#define AUTO_REFRESH_S 1800
#define NOW_Y          38
#define NOW_H          64
#define DAYS_Y         104
#define ROW_H          16

enum { ID_PLACE = 1, ID_REFRESH, ID_NOW, ID_DAYS, ID_STATUS };
enum { CMD_PREFS = 1, CMD_ABOUT };

static void now_draw(ui_widget_t *w);
static void days_draw(ui_widget_t *w);
static void status_draw(ui_widget_t *w);
static ui_gadget_t s_now_g = {now_draw, NULL};
static ui_gadget_t s_days_g = {days_draw, NULL};
static ui_gadget_t s_status_g = {status_draw, NULL};

/* The place popup: "Here (GPS)" when there is a fix, then every built-in city */
#define PLACES_MAX 80
static const char *s_place_items[PLACES_MAX];
static int s_place_city[PLACES_MAX]; /* wx_cities index, -1 = GPS */
static ui_list_t s_place_list = {s_place_items, 0, 0, 0, NULL};
static char s_place_text[WX_PLACE + 8];

static ui_widget_t s_w[] = {
    {ID_PLACE, UI_POPUP, 0, {4, 18, 160, 16}, s_place_text, NULL, 0, &s_place_list, UI_A_WIDE},
    {ID_REFRESH, UI_BUTTON, 0, {182, 18, 54, 16}, "Refresh", NULL, 0, NULL, UI_A_RIGHT},
    {ID_NOW, UI_GADGET, 0, {0, NOW_Y, 240, NOW_H}, NULL, NULL, 0, &s_now_g, UI_A_WIDE},
    {ID_DAYS, UI_GADGET, 0, {0, DAYS_Y, 240, 7 * ROW_H}, NULL, NULL, 0, &s_days_g, UI_A_FILL},
    {ID_STATUS,
     UI_GADGET,
     0,
     {0, 216, 240, 24},
     NULL,
     NULL,
     0,
     &s_status_g,
     UI_A_BOTTOM | UI_A_WIDE},
};

static const ui_menu_item_t s_opt_items[] = {
    {CMD_PREFS, "Preferences...", 'R'}, {0, NULL, 0}, {CMD_ABOUT, "About Weather", 0}};
static const ui_menu_t s_menus[] = {{"Options", s_opt_items, 3}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static ui_form_t s_form = {
    .title = "Weather",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
    .menu = &s_menubar,
};

static weather_t *s_wx;         /* on the app heap */
static weather_place_t s_place; /* shown / asked for */
static bool s_picked;           /* the user chose the place in the popup */
static bool s_have_place;
static bool s_waiting_wifi; /* asked while Wi-Fi was down: ask when it connects */

/* The forecast in hand is for the place shown (a failed request for another place keeps
 * the old one, but it is not shown under the new name). */
static bool same_shown(void)
{
    return s_wx && s_wx->have && s_wx->place.gps == s_place.gps &&
           (s_place.gps ? true : !strcmp(s_wx->place.tz_id, s_place.tz_id));
}

/* ---- Drawing --------------------------------------------------------------------------- */

static ui_color_t fg(void)
{
    return ui_role(UI_ROLE_TEXT);
}

static void degree_mark(int x, int y, int r, ui_color_t c) /* the fonts have no ° */
{
    if (r <= 2) {
        ui_fb_hline(x + 1, y, 2, c);
        ui_fb_hline(x + 1, y + 3, 2, c);
        ui_fb_vline(x, y + 1, 2, c);
        ui_fb_vline(x + 3, y + 1, 2, c);
    } else {
        ui_fill_circle(x + r, y + r, r, c);
        ui_fill_circle(x + r, y + r, r - 2, ui_role(UI_ROLE_FORM_BG));
    }
}

/* "12°" in a font; returns the width drawn. */
static int temp_draw(const ui_font_t *f, int x, int y, int16_t c10, ui_color_t c)
{
    char t[12];
    wx_temp_text(c10, weather_fahrenheit(), t, sizeof(t));
    int w = ui_text_draw(f, x, y, t, c) - x;
    if (c10 != WX_NONE) {
        bool big = f == &ui_font_large;
        degree_mark(x + w + 1, y + (big ? 3 : 2), big ? 3 : 1, c);
        w += big ? 9 : 6;
    }
    return w;
}

static int temp_width(const ui_font_t *f, int16_t c10)
{
    char t[12];
    wx_temp_text(c10, weather_fahrenheit(), t, sizeof(t));
    return ui_text_width(f, t) + (c10 == WX_NONE ? 0 : f == &ui_font_large ? 9 : 6);
}

/* "8° / 3°" with the slash in a fixed column ending at rx; returns where it starts. */
static int hilo_draw(int rx, int y, const wx_day_t *d, ui_color_t c)
{
    int lw = temp_width(&ui_font_std, d->lo), hw = temp_width(&ui_font_std, d->hi);
    temp_draw(&ui_font_std, rx - lw, y, d->lo, ui_theme_is_color() ? UI_BLUE : c);
    int sx = rx - 26;
    ui_text_draw(&ui_font_std, sx, y, "/", c);
    temp_draw(&ui_font_std, sx - 3 - hw, y, d->hi, c);
    return sx - 30;
}

static void now_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t c = fg();
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    if (!same_shown()) {
        char msg[sizeof(s_place_text) + 32];
        if (!s_have_place) {
            snprintf(msg, sizeof(msg), "Choose a city in Preferences.");
        } else if (s_wx && s_wx->state == WEATHER_BUSY) {
            snprintf(msg, sizeof(msg), "Getting the forecast...");
        } else {
            snprintf(msg, sizeof(msg), "No forecast for %s yet.", s_place_text);
        }
        ui_draw_text_centered(&ui_font_std, r, msg, c);
        return;
    }
    const wx_forecast_t *f = &s_wx->f;
    wx_icon_draw((wx_cond_t)f->cond, f->night, r.x + 8, r.y + 6, 44, false);
    int x = r.x + 62;
    int tw = temp_draw(&ui_font_large, x, r.y + 4, f->temp, c);
    ui_text_draw(&ui_font_bold, x + tw, r.y + 6, weather_fahrenheit() ? "F" : "C", c);
    /* today's high and low beside it */
    if (f->ndays > 0) {
        const wx_day_t *d = &f->days[0];
        int hx = r.x + r.w - 6;
        int lw = temp_width(&ui_font_std, d->lo), hw = temp_width(&ui_font_std, d->hi);
        ui_text_draw(&ui_font_small, hx - (hw > lw ? hw : lw) - 24, r.y + 7, "High", c);
        temp_draw(&ui_font_std, hx - hw, r.y + 4, d->hi, c);
        ui_text_draw(&ui_font_small, hx - (hw > lw ? hw : lw) - 24, r.y + 21, "Low", c);
        temp_draw(&ui_font_std, hx - lw, r.y + 18, d->lo, c);
    }
    ui_text_draw_trunc(&ui_font_bold, x, r.y + 30, f->text, r.w - x - 4, c);
    /* wind and humidity */
    char line[64] = "";
    if (f->wind != WX_NONE) {
        int v = weather_fahrenheit() ? (f->wind * 2237 + 5000) / 10000 /* mph */
                                     : (f->wind * 36 + 50) / 100;      /* km/h */
        snprintf(line, sizeof(line), "Wind %d %s %s", v, weather_fahrenheit() ? "mph" : "km/h",
                 wx_compass(f->wind_dir));
    }
    if (f->humidity != WX_NONE) {
        size_t l = strlen(line);
        snprintf(line + l, sizeof(line) - l, "%sHumidity %d%%", l ? ", " : "", f->humidity);
    }
    ui_text_draw_trunc(&ui_font_small, x, r.y + 47, line, r.w - x - 4, c);
    ui_fb_hline(r.x + 4, r.y + r.h - 1, r.w - 8, ui_role(UI_ROLE_FRAME));
}

static void day_name(const wx_forecast_t *f, int i, char *out, int cap)
{
    int y, m, d;
    dt_civil_from_days(f->days[i].day, &y, &m, &d);
    int32_t today = dt_day_of(tz_now());
    if (f->days[i].day == today) {
        snprintf(out, (size_t)cap, "Today");
    } else {
        snprintf(out, (size_t)cap, "%s %d", dt_wday_short[dt_weekday(y, m, d)], d);
    }
}

static void days_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t c = fg();
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    if (!same_shown()) {
        return;
    }
    const wx_forecast_t *f = &s_wx->f;
    /* taller rows on a bigger screen (the app area grows), up to 26 px */
    int row_h = r.h / WX_DAYS > 26 ? 26 : r.h / WX_DAYS < ROW_H ? ROW_H : r.h / WX_DAYS;
    int rows = r.h / row_h, icon = row_h - 1 > 20 ? 20 : row_h - 1, ty = (row_h - 14) / 2;
    for (int i = 0; i < f->ndays && i < rows; i++) {
        const wx_day_t *d = &f->days[i];
        int y = r.y + i * row_h;
        char name[16];
        day_name(f, i, name, sizeof(name));
        ui_text_draw(&ui_font_bold, r.x + 4, y + ty + 1, name, c);
        wx_icon_draw((wx_cond_t)d->cond, false, r.x + 54, y + (row_h - 1 - icon) / 2, icon, false);
        /* right: high / low, and the chance of rain before them */
        int text_end = hilo_draw(r.x + r.w - 4, y + ty + 1, d, c);
        if (d->pop != WX_NONE && d->pop >= 10) {
            char pop[8];
            snprintf(pop, sizeof(pop), "%d%%", d->pop);
            int pw = ui_text_width(&ui_font_small, pop);
            ui_text_draw(&ui_font_small, text_end - pw + 2, y + ty + 4, pop,
                         ui_theme_is_color() ? UI_BLUE : c);
            text_end -= pw + 2;
        }
        int tx = r.x + 56 + icon + 2;
        ui_text_draw_trunc(&ui_font_std, tx, y + ty + 1, d->text, text_end - tx - 2, c);
        if (i + 1 < f->ndays && i + 1 < rows) {
            ui_draw_dotted_hline(r.x + 4, y + row_h - 1, r.w - 8, ui_role(UI_ROLE_FRAME));
        }
    }
}

static void status_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t c = fg();
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    char line[96] = "";
    if (s_wx && s_wx->state == WEATHER_BUSY) {
        snprintf(line, sizeof(line), "Getting the forecast...");
    } else if (s_wx && s_wx->state == WEATHER_FAILED && s_wx->error[0]) {
        snprintf(line, sizeof(line), "%s", s_wx->error);
    } else if (!same_shown()) {
        /* nothing */
    } else if (s_wx->note[0]) {
        snprintf(line, sizeof(line), "%s", s_wx->note);
    } else {
        dt_t t;
        dt_from_secs(tz_local(s_wx->fetched), &t);
        char tm[16];
        dt_format_time(t.hour, t.min, tm, sizeof(tm));
        if (dt_day_of(tz_local(s_wx->fetched)) == dt_day_of(tz_now())) {
            snprintf(line, sizeof(line), "Updated %s", tm);
        } else {
            snprintf(line, sizeof(line), "Updated %s %d, %s", dt_month_short[t.month - 1], t.day,
                     tm);
        }
    }
    ui_text_draw_trunc(&ui_font_small, r.x + 4, r.y + 1, line, r.w - 8, c);
    if (same_shown()) {
        ui_text_draw_trunc(&ui_font_small, r.x + 4, r.y + 12, wx_service_credit(s_wx->from),
                           r.w - 8, c);
    }
}

/* The popup's text: the place's name; a GPS position by the name the service gave it. */
static void place_text(void)
{
    if (s_place.gps && s_wx && s_wx->have && s_wx->place.gps &&
        strcmp(s_wx->place.name, "Here (GPS)")) {
        snprintf(s_place_text, sizeof(s_place_text), "Here: %s", s_wx->place.name);
    } else if (s_have_place) {
        snprintf(s_place_text, sizeof(s_place_text), "%s", s_place.name);
    }
    s_w[0].text = s_place_text; /* choosing in the popup points it at the item */
}

static void redraw_data(void)
{
    place_text();
    ui_form_draw_widget(&s_form, ID_PLACE);
    ui_form_draw_widget(&s_form, ID_NOW);
    ui_form_draw_widget(&s_form, ID_DAYS);
    ui_form_draw_widget(&s_form, ID_STATUS);
}

/* ---- Places ---------------------------------------------------------------------------- */

static bool gps_ready(void)
{
    return weather_use_gps() && gps_present() && gps_fix_current();
}

static void build_places(void)
{
    int n = 0;
    if (gps_ready()) {
        s_place_items[n] = "Here (GPS)";
        s_place_city[n++] = -1;
    }
    for (int i = 0; i < wx_city_count && n < PLACES_MAX; i++) {
        s_place_items[n] = wx_cities[i].name;
        s_place_city[n++] = i;
    }
    s_place_list.count = (int16_t)n;
    s_place_list.sel = 0;
    for (int i = 0; i < n; i++) {
        if (s_place.gps ? s_place_city[i] < 0
                        : s_place_city[i] >= 0 &&
                              !strcmp(wx_cities[s_place_city[i]].tz_id, s_place.tz_id)) {
            s_place_list.sel = (int16_t)i;
        }
    }
}

static void set_place(const weather_place_t *p)
{
    s_place = *p;
    s_have_place = true;
    place_text();
    build_places();
}

static bool place_gps(weather_place_t *p)
{
    if (!gps_ready()) {
        return false;
    }
    const nmea_fix_t *fx = gps_fix();
    weather_place_at(fx->lat, fx->lon, p);
    return true;
}

/* The place to show when opening, or after Preferences change. */
static void choose_place(void)
{
    weather_place_t p;
    if (place_gps(&p) || weather_place_default(&p)) {
        set_place(&p);
    } else {
        s_have_place = false;
        snprintf(s_place_text, sizeof(s_place_text), "Choose a city");
        s_w[0].text = s_place_text;
        build_places();
    }
}

/* ---- Getting ---------------------------------------------------------------------------- */

static void refresh(bool force)
{
    if (!s_wx || !s_have_place) {
        return;
    }
    weather_refresh(s_wx, &s_place, force);
    s_waiting_wifi = s_wx->state == WEATHER_FAILED && hal_wifi_state() != HAL_WIFI_CONNECTED;
    redraw_data();
    if (s_wx->state == WEATHER_BUSY) {
        os_set_timeout(250);
    }
}

static void refresh_if_old(void)
{
    if (!same_shown() || hal_rtc_get() - s_wx->fetched >= AUTO_REFRESH_S ||
        (s_wx->from == WX_SVC_METNO && hal_rtc_get() >= s_wx->expires)) {
        refresh(false);
    }
}

/* ---- Dialogs ---------------------------------------------------------------------------- */

static bool choose_service_first(void)
{
    int b = ui_alert(UI_ALERT_CONFIRM, "Weather Service",
                     "Where should forecasts come from? The US National Weather Service covers "
                     "the United States; MET Norway covers the whole world. More choices are in "
                     "Preferences.",
                     "MET Norway|US NWS|More...");
    if (b == 0 || b == 1) {
        weather_set_service(b == 0 ? WX_SVC_METNO : WX_SVC_NWS);
        return true;
    }
    if (b == 2) {
        return weather_prefs_dialog();
    }
    return false;
}

enum {
    P_SVC = 1,
    P_KEY_L,
    P_KEY,
    P_KEY_HINT,
    P_UNITS_L,
    P_C,
    P_F,
    P_CITY_L,
    P_CITY,
    P_GPS,
    P_OK,
    P_CANCEL,
    P_SVC_L,
    P_GPS_L
};

static const char *const s_svc_items[] = {"MET Norway", "US National Weather Service",
                                          "OpenWeatherMap (key)", "Pirate Weather (key)"};
static const wx_service_t s_svc_of[] = {WX_SVC_METNO, WX_SVC_NWS, WX_SVC_OWM, WX_SVC_PIRATE};

static void prefs_key_shown(ui_form_t *f, int svc_i, char keys[][WEATHER_KEY_MAX + 1],
                            ui_field_t *field, char *hint, int hint_cap)
{
    wx_service_t s = s_svc_of[svc_i];
    bool keyed = wx_service_needs_key(s);
    ui_form_show(f, P_KEY_L, keyed);
    ui_form_show(f, P_KEY, keyed);
    if (keyed) {
        field->buf = keys[s == WX_SVC_OWM ? 0 : 1];
        field->len = (uint16_t)strlen(field->buf);
        field->cursor = field->len;
        snprintf(hint, (size_t)hint_cap, "Free key: %s",
                 s == WX_SVC_OWM ? "openweathermap.org" : "pirateweather.net");
    } else {
        snprintf(hint, (size_t)hint_cap, "%s",
                 s == WX_SVC_NWS ? "No key needed. Covers the US only."
                                 : "No key needed. Covers the whole world.");
    }
}

bool weather_prefs_dialog(void)
{
    static char keys[2][WEATHER_KEY_MAX + 1];
    static char hint[64];
    static char city_text[WX_PLACE + 16];
    static const char *city_items[PLACES_MAX];
    static ui_list_t svc_list = {s_svc_items, 4, 0, 0, NULL};
    static ui_list_t city_list = {city_items, 0, 0, 0, NULL};
    static ui_field_t key_field = {keys[0], WEATHER_KEY_MAX + 1, 0, 0, 0, false, true, 0};
    static ui_widget_t w[] = {
        {P_SVC_L, UI_LABEL, UI_F_RIGHT, {2, 22, 56, 16}, "Service:", &ui_font_bold, 0, NULL},
        {P_SVC, UI_POPUP, 0, {62, 22, 174, 16}, "", NULL, 0, &svc_list, UI_A_WIDE},
        {P_KEY_L, UI_LABEL, UI_F_RIGHT, {2, 42, 56, 16}, "Key:", &ui_font_bold, 0, NULL},
        {P_KEY, UI_FIELD, 0, {62, 42, 172, 14}, NULL, NULL, 0, &key_field, UI_A_WIDE},
        {P_KEY_HINT, UI_LABEL, 0, {62, 59, 176, 11}, hint, &ui_font_small, 0, NULL, UI_A_WIDE},
        {P_UNITS_L, UI_LABEL, UI_F_RIGHT, {2, 78, 56, 16}, "Units:", &ui_font_bold, 0, NULL},
        {P_C, UI_PUSH, 0, {62, 78, 60, 16}, "Celsius", NULL, 1, NULL},
        {P_F, UI_PUSH, 0, {121, 78, 70, 16}, "Fahrenheit", NULL, 1, NULL},
        {P_CITY_L, UI_LABEL, UI_F_RIGHT, {2, 102, 56, 16}, "City:", &ui_font_bold, 0, NULL},
        {P_CITY, UI_POPUP, 0, {62, 102, 174, 16}, city_text, NULL, 0, &city_list, UI_A_WIDE},
        {P_GPS_L, UI_LABEL, UI_F_RIGHT, {2, 126, 56, 16}, "GPS:", &ui_font_bold, 0, NULL},
        {P_GPS, UI_CHECK, 0, {62, 126, 174, 16}, "Use the GPS module", NULL, 0, NULL, UI_A_WIDE},
        {P_OK, UI_BUTTON, 0, {6, 220, 40, 16}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
        {P_CANCEL, UI_BUTTON, 0, {52, 220, 50, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    };
    static ui_form_t f = {.title = "Weather Preferences", .widgets = w, .count = 14};

    /* the current settings */
    weather_key(WX_SVC_OWM, keys[0], sizeof(keys[0]));
    weather_key(WX_SVC_PIRATE, keys[1], sizeof(keys[1]));
    int svc_i = 0;
    for (int i = 0; i < 4; i++) {
        if (s_svc_of[i] == weather_service()) {
            svc_i = i;
        }
    }
    svc_list.sel = (int16_t)svc_i;
    w[1].text = s_svc_items[svc_i];
    weather_place_t home;
    int z = tz_device_index();
    int home_city = z >= 0 ? wx_city_find(tz_zones[z].id) : -1;
    if (home_city >= 0) {
        weather_place_city(home_city, &home);
    }
    static char home_item[WX_PLACE + 16];
    snprintf(home_item, sizeof(home_item), "Home city%s%s%s", home_city >= 0 ? " (" : "",
             home_city >= 0 ? home.name : "", home_city >= 0 ? ")" : "");
    city_items[0] = home_item;
    for (int i = 0; i < wx_city_count && i + 1 < PLACES_MAX; i++) {
        city_items[i + 1] = wx_cities[i].name;
    }
    city_list.count = (int16_t)(wx_city_count + 1);
    int city = wx_city_find(weather_city());
    city_list.sel = (int16_t)(city + 1);
    snprintf(city_text, sizeof(city_text), "%s", city_items[city + 1]);
    bool fahr = weather_fahrenheit();
    w[6].flags = fahr ? 0 : UI_F_ON;
    w[7].flags = fahr ? UI_F_ON : 0;
    w[11].flags = weather_use_gps() ? UI_F_ON : 0;
    prefs_key_shown(&f, svc_i, keys, &key_field, hint, sizeof(hint));
    f.track = -1;
    f.focus = 0;
    ui_form_draw(&f);

    bool ok = false;
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
            continue;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_POPUP_SELECT && e.ctl.id == P_SVC && e.ctl.value >= 0 &&
            e.ctl.value < 4) {
            svc_i = e.ctl.value;
            w[1].text = s_svc_items[svc_i];
            prefs_key_shown(&f, svc_i, keys, &key_field, hint, sizeof(hint));
            if (wx_service_needs_key(s_svc_of[svc_i])) {
                ui_form_set_focus(&f, P_KEY);
            }
            ui_form_draw(&f);
        } else if (e.type == EVT_POPUP_SELECT && e.ctl.id == P_CITY && e.ctl.value >= 0) {
            city = e.ctl.value - 1;
            snprintf(city_text, sizeof(city_text), "%s", city_items[e.ctl.value]);
            ui_form_draw_widget(&f, P_CITY);
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == P_OK) {
            ok = true;
            break;
        } else if ((e.type == EVT_CTL_SELECT && e.ctl.id == P_CANCEL) ||
                   (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        }
    }
    if (ok) {
        wx_service_t s = s_svc_of[svc_i];
        weather_set_key(WX_SVC_OWM, keys[0]);
        weather_set_key(WX_SVC_PIRATE, keys[1]);
        weather_set_service(s);
        weather_set_fahrenheit(ui_form_is_on(&f, P_F));
        weather_set_city(city >= 0 ? wx_cities[city].tz_id : "");
        weather_set_use_gps(ui_form_is_on(&f, P_GPS));
    }
    evt_post_simple(EVT_REDRAW);
    return ok;
}

/* ---- App ------------------------------------------------------------------------------- */

static void wapp_start(void)
{
    s_wx = os_app_alloc(sizeof(weather_t));
    char *buf = os_app_alloc(WEATHER_BUF);
    if (!s_wx || !buf) {
        s_wx = NULL;
        ui_alert(UI_ALERT_ERROR, "Weather", "Not enough memory.", "OK");
        os_switch_app(NULL);
        return;
    }
    weather_init(s_wx, buf, WEATHER_BUF);
    s_picked = false;
    s_waiting_wifi = false;
    if (gps_present() && weather_use_gps()) {
        gps_want(true);
    }
    choose_place();
    ui_form_draw(&s_form);
    if (weather_service() == WX_SVC_NONE) {
        if (!choose_service_first()) {
            return; /* asked again next time; Refresh or Preferences can choose too */
        }
        choose_place();
        ui_form_draw(&s_form);
    }
    refresh_if_old();
}

static void wapp_stop(void)
{
    if (s_wx) {
        weather_cancel(s_wx);
    }
    gps_want(false);
    s_wx = NULL;
}

static bool wapp_net(const evt_t *e);

static void wapp_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_form);
        return;
    }
    if (!s_wx) {
        return;
    }
    if (e->type == EVT_NET) {
        if (wapp_net(e)) {
            return;
        }
    }
    if (e->type == EVT_WIFI) {
        if (s_waiting_wifi && hal_wifi_state() == HAL_WIFI_CONNECTED) {
            s_waiting_wifi = false;
            refresh(false);
        }
        return;
    }
    if (e->type == EVT_EXP) {
        if (e->ctl.id == GPS_EV_UPDATE && !s_picked && !s_place.gps && gps_ready()) {
            choose_place(); /* the first fix: the forecast for here */
            ui_form_draw_widget(&s_form, ID_PLACE);
            refresh(false);
        } else if (e->ctl.id == EXP_EV_READY && gps_present() && weather_use_gps()) {
            gps_want(true);
        }
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    switch (e->type) {
    case EVT_NIL:
        if (s_wx->state == WEATHER_BUSY) {
            weather_tick(s_wx);
            if (s_wx->state != WEATHER_BUSY) {
                redraw_data();
            } else {
                os_set_timeout(250);
            }
        }
        break;
    case EVT_CTL_SELECT:
        if (e->ctl.id == ID_REFRESH) {
            if (weather_service() == WX_SVC_NONE && !choose_service_first()) {
                break;
            }
            refresh(true);
        }
        break;
    case EVT_POPUP_SELECT:
        if (e->ctl.id == ID_PLACE && e->ctl.value >= 0 && e->ctl.value < s_place_list.count) {
            int c = s_place_city[e->ctl.value];
            weather_place_t p;
            if (c < 0 ? place_gps(&p) : (weather_place_city(c, &p), true)) {
                s_picked = true;
                set_place(&p);
                ui_form_draw_widget(&s_form, ID_PLACE);
                refresh(false);
            }
        }
        break;
    case EVT_MENU:
        if (e->ctl.id == CMD_PREFS) {
            if (weather_prefs_dialog()) {
                s_picked = false;
                if (gps_present() && weather_use_gps()) {
                    gps_want(true);
                }
                choose_place();
                ui_form_draw(&s_form);
                refresh(false);
            }
        } else if (e->ctl.id == CMD_ABOUT) {
            ui_alert(UI_ALERT_INFO, "About Weather",
                     "Forecasts over Wi-Fi from MET Norway (CC BY 4.0), the US National Weather "
                     "Service, OpenWeatherMap or Pirate Weather. The last forecast is kept on the "
                     "card.",
                     "OK");
        }
        break;
    default:
        break;
    }
}

static bool wapp_net(const evt_t *e)
{
    if (!s_wx || !weather_handle(s_wx, e)) {
        return false;
    }
    if (s_wx->state != WEATHER_BUSY) {
        redraw_data();
    }
    return true;
}

const os_app_t weather_app = {
    .name = "weather",
    .title = "Weather",
    .start = wapp_start,
    .handle = wapp_handle,
    .stop = wapp_stop,
    .draw_icon = icon_weather,
    .categories = PDA_CAT_UTILITIES,
};
