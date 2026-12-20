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
 *
 * Tapping a day shows its hours; an alert in force shows on the status line, and tapping
 * it shows what it says. With the Environment Sensor module in, the status line also
 * shows the indoor temperature and humidity (read every 30 s; the CO2 sensor stays off).
 */
#include "apps/weather/weather_app.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/weather/wx_icons.h"
#include "hal.h"
#include "os/dt.h"
#include "os/envsense.h"
#include "os/exp.h"
#include "os/part.h"
#include "os/gps.h"
#include "os/os.h"
#include "os/tz.h"
#include "os/tr.h"
#include "os/weather.h"
#include "os/wxwatch.h"
#include "os/wx_city.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/form.h"
#include "pda.h"

#define AUTO_REFRESH_S 1800
#define ENV_EVERY_MS   30000
#define NOW_Y          38
#define NOW_H          64
#define DAYS_Y         104
#define ROW_H          16

enum { ID_PLACE = 1, ID_REFRESH, ID_NOW, ID_DAYS, ID_STATUS };
enum { CMD_PREFS = 1, CMD_HOURS, CMD_ALERTS, CMD_ABOUT };

static void now_draw(ui_widget_t *w);
static void days_draw(ui_widget_t *w);
static bool days_handle(ui_widget_t *w, const evt_t *e);
static void status_draw(ui_widget_t *w);
static bool status_handle(ui_widget_t *w, const evt_t *e);
static ui_gadget_t s_now_g = {now_draw, NULL};
static bool days_spot(ui_widget_t *w, int i, ui_rect_t *r);
static bool status_spot(ui_widget_t *w, int i, ui_rect_t *r);
static ui_gadget_t s_days_g = {days_draw, days_handle, days_spot, 0};
static ui_gadget_t s_status_g = {status_draw, status_handle, status_spot, 0};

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

static const ui_menu_item_t s_fc_items[] = {{CMD_HOURS, "Hourly Forecast", 'H'},
                                            {CMD_ALERTS, "Weather Alerts", 'W'}};
static const ui_menu_item_t s_opt_items[] = {
    {CMD_PREFS, "Preferences...", 'R'}, {0, NULL, 0}, {CMD_ABOUT, "About Weather", 0}};
static const ui_menu_t s_menus[] = {{"Forecast", s_fc_items, 2}, {"Options", s_opt_items, 3}};
static const ui_menubar_t s_menubar = {s_menus, 2};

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
static int s_open_day = -1; /* a day row was tapped: its hours, once the form is done */
static bool s_open_alert;   /* the alert line was tapped */
static unsigned s_env_has;  /* the Environment Sensor module's chips (ENV_HAS_*), 0 none */
static env_reading_t s_env; /* its latest reading */
static uint64_t s_env_next; /* ms: the next reading */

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
        snprintf(out, (size_t)cap, "%s %d", tr(dt_wday_short[dt_weekday(y, m, d)]), d);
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

static int alerts_now(int out[WX_ALERTS])
{
    return s_wx && same_shown() ? weather_alerts_now(s_wx, hal_rtc_get(), out) : 0;
}

/* "21° 45%" indoors, right-aligned at rx; returns where it starts (rx if nothing). */
static int indoor_draw(int rx, int y, ui_color_t c)
{
    if (!(s_env.has & ENV_HAS_TEMP)) {
        return rx;
    }
    char t[12], h[12] = "";
    int16_t c10 = (int16_t)(s_env.temp_mc / 100);
    wx_temp_text(c10, weather_fahrenheit(), t, sizeof(t));
    if (s_env.has & ENV_HAS_HUMIDITY) {
        snprintf(h, sizeof(h), " %ld%%", (long)((s_env.rh_mpct + 500) / 1000));
    }
    int hw = ui_text_width(&ui_font_small, h), tw = ui_text_width(&ui_font_small, t);
    int x = rx - hw - 6 - tw;
    int lx = x - ui_text_width(&ui_font_small, "Indoors ");
    ui_text_draw(&ui_font_small, lx, y, "Indoors ", c);
    ui_text_draw(&ui_font_small, x, y, t, c);
    degree_mark(x + tw + 1, y + 2, 1, c);
    ui_text_draw(&ui_font_small, x + tw + 6, y, h, c);
    return lx - 6;
}

static void status_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t c = fg();
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    int al[WX_ALERTS], nal = alerts_now(al);
    int busy = s_wx && s_wx->state == WEATHER_BUSY;
    if (nal > 0 && !busy) {
        /* the alert, in reverse so it is seen */
        const wx_alert_t *a = &s_wx->f.alerts[al[0]];
        const char *line = a->event;
        char more[8] = "";
        if (nal > 1) {
            snprintf(more, sizeof(more), " +%d", (nal - 1) % 10);
        }
        ui_color_t bg = ui_theme_is_color() && a->severity >= WX_SEV_SEVERE ? UI_RED
                        : ui_theme_is_color()                               ? UI_YELLOW
                                                                            : c;
        ui_color_t tx = ui_theme_is_color() && a->severity < WX_SEV_SEVERE
                            ? ui_role(UI_ROLE_TEXT)
                            : ui_role(UI_ROLE_FORM_BG);
        ui_fb_fill_rect(r.x + 2, r.y + 1, r.w - 4, 11, bg);
        int ax = ui_text_draw(&ui_font_small, r.x + 5, r.y + 1, "Alert:", tx) + 4;
        int mw = ui_text_width(&ui_font_small, more);
        ui_text_draw_trunc(&ui_font_small, ax, r.y + 1, line, r.x + r.w - 9 - mw - ax, tx);
        ui_text_draw(&ui_font_small, r.x + r.w - 5 - mw, r.y + 1, more, tx);
        int cx = indoor_draw(r.x + r.w - 4, r.y + 13, c);
        ui_text_draw_trunc(&ui_font_small, r.x + 4, r.y + 13, wx_service_credit(s_wx->from),
                           cx - r.x - 8, c);
        return;
    }
    char line[96] = "";
    if (busy) {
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
            char md[16];
            dt_format_month_day(t.month, t.day, md, sizeof(md));
            snprintf(line, sizeof(line), "Updated %s, %s", md, tm);
        }
    }
    int lx = indoor_draw(r.x + r.w - 4, r.y + 1, c);
    ui_text_draw_trunc(&ui_font_small, r.x + 4, r.y + 1, line, lx - r.x - 4, c);
    if (same_shown()) {
        ui_text_draw_trunc(&ui_font_small, r.x + 4, r.y + 12, wx_service_credit(s_wx->from),
                           r.w - 8, c);
    }
}

/* A tap on a day: its hours (opened once the form has finished with the tap). */
static bool days_handle(ui_widget_t *w, const evt_t *e)
{
    if (!same_shown() || (e->type != EVT_PEN_DOWN && e->type != EVT_PEN_UP)) {
        return e->type == EVT_PEN_MOVE;
    }
    const wx_forecast_t *f = &s_wx->f;
    ui_rect_t r = w->r;
    int row_h = r.h / WX_DAYS > 26 ? 26 : r.h / WX_DAYS < ROW_H ? ROW_H : r.h / WX_DAYS;
    int i = (e->pen.y - r.y) / row_h;
    if (e->type == EVT_PEN_UP && i >= 0 && i < f->ndays && e->pen.y >= r.y &&
        e->pen.y < r.y + r.h) {
        s_open_day = i;
    }
    return true;
}

static bool days_spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    int h = w->r.h / WX_DAYS > 26 ? 26 : w->r.h / WX_DAYS < ROW_H ? ROW_H : w->r.h / WX_DAYS;
    *r = ui_rect(w->r.x, w->r.y + i * h, w->r.w, h);
    return same_shown() && i < s_wx->f.ndays && r->y + h <= w->r.y + w->r.h;
}

/* The alert. */
static bool status_spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    int al[WX_ALERTS];
    *r = ui_rect(w->r.x, w->r.y, w->r.w, 13);
    return i == 0 && alerts_now(al) > 0;
}

static bool status_handle(ui_widget_t *w, const evt_t *e)
{
    (void)w;
    int al[WX_ALERTS];
    if (alerts_now(al) == 0) {
        return false;
    }
    if (e->type == EVT_PEN_UP && e->pen.y < w->r.y + 12) {
        s_open_alert = true;
    }
    return e->type == EVT_PEN_DOWN || e->type == EVT_PEN_UP || e->type == EVT_PEN_MOVE;
}

/* ---- The hours of a day ------------------------------------------------------------- */

static tz_rule_t s_hours_tz;
static int32_t s_hours_day; /* the local day shown */
static char s_hours_title[40];

static void hour_text(int64_t utc, char *out, int cap)
{
    int64_t l = tz_rule_local(&s_hours_tz, utc);
    int h = (int)(((l % 86400) + 86400) % 86400 / 3600);
    dt_format_hour(h, out, cap);
}

/* The steps of the day shown: first index and count. */
static int hours_of_day(int *first)
{
    const wx_forecast_t *f = &s_wx->f;
    int n = 0;
    *first = -1;
    int64_t now = hal_rtc_get();
    for (int i = 0; i < f->nhours; i++) {
        const wx_hour_t *h = &f->hours[i];
        if (h->time + h->hours * 3600 <= now) {
            continue; /* over */
        }
        if (dt_day_of(tz_rule_local(&s_hours_tz, h->time)) == s_hours_day) {
            if (*first < 0) {
                *first = i;
            }
            n++;
        }
    }
    return n;
}

static void hours_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t c = fg();
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    int first, n = hours_of_day(&first);
    if (n == 0) {
        ui_draw_text_centered(&ui_font_std, r, "No hourly forecast for this day.", c);
        return;
    }
    int rows = (n + 1) / 2;
    int row_h = r.h / rows > 20 ? 20 : r.h / rows;
    if (row_h < 13) {
        row_h = 13;
        rows = r.h / row_h;
    }
    int col_w = r.w / 2, icon = row_h - 2 > 18 ? 18 : row_h - 2;
    const wx_forecast_t *f = &s_wx->f;
    for (int k = 0; k < n && k < rows * 2; k++) {
        const wx_hour_t *h = &f->hours[first + k];
        int x = r.x + (k / rows) * col_w, y = r.y + (k % rows) * row_h;
        int ty = y + (row_h - 12) / 2;
        char t[12];
        hour_text(h->time, t, sizeof(t));
        ui_text_draw(&ui_font_std, x + 4 + 36 - ui_text_width(&ui_font_std, t), ty, t, c);
        wx_icon_draw((wx_cond_t)h->cond, h->night, x + 44, y + (row_h - icon) / 2, icon, false);
        temp_draw(&ui_font_bold, x + 48 + icon, ty, h->temp, c);
        char extra[12] = "";
        if (h->pop != WX_NONE && h->pop >= 10) {
            snprintf(extra, sizeof(extra), "%d%%", h->pop);
        } else if (h->pop == WX_NONE && h->precip != WX_NONE && h->precip > 0) {
            snprintf(extra, sizeof(extra), "%d.%dmm", h->precip / 10, h->precip % 10);
        }
        ui_text_draw(&ui_font_small, x + col_w - 4 - ui_text_width(&ui_font_small, extra), ty + 2,
                     extra, ui_theme_is_color() ? UI_BLUE : c);
        if (k % rows + 1 < rows && k + 1 < n) {
            ui_draw_dotted_hline(x + 4, y + row_h - 1, col_w - 8, ui_role(UI_ROLE_FRAME));
        }
    }
    if (n > rows) {
        ui_fb_vline(r.x + col_w, r.y, rows * row_h, ui_role(UI_ROLE_FRAME));
    }
}

static char s_hours_note[64];

/* The title, and the note under the list: the place, and the steps' length if not 1 h. */
static void hours_title(void)
{
    int first, n = hours_of_day(&first), step = 1;
    for (int k = 0; k < n; k++) {
        int hh = s_wx->f.hours[first + k].hours;
        step = hh > step ? hh : step;
    }
    if (step > 1) {
        snprintf(s_hours_note, sizeof(s_hours_note), "%.40s, %d-hour steps", s_place_text, step);
    } else {
        snprintf(s_hours_note, sizeof(s_hours_note), "%.40s", s_place_text);
    }
    int y, m, d;
    dt_civil_from_days(s_hours_day, &y, &m, &d);
    char md[16];
    dt_format_month_day(m, d, md, sizeof(md));
    snprintf(s_hours_title, sizeof(s_hours_title), "%s, %s", tr(dt_wday_short[dt_weekday(y, m, d)]), md);
}

enum { H_TITLE = 1, H_PREV, H_NEXT, H_LIST, H_DONE, H_NOTE };

/* The hours of the forecast's day `i`; < and > go to the other days that have hours. */
static void hours_dialog(int i)
{
    static ui_gadget_t list_g = {hours_draw, NULL};
    static ui_widget_t w[] = {
        {H_PREV, UI_BUTTON, 0, {4, 18, 18, 16}, "<", NULL, 0, NULL},
        {H_TITLE,
         UI_LABEL,
         UI_F_CENTER,
         {24, 19, 192, 14},
         s_hours_title,
         &ui_font_bold,
         0,
         NULL,
         UI_A_WIDE},
        {H_NEXT, UI_BUTTON, 0, {218, 18, 18, 16}, ">", NULL, 0, NULL, UI_A_RIGHT},
        {H_LIST, UI_GADGET, 0, {0, 38, 240, 178}, NULL, NULL, 0, &list_g, UI_A_FILL},
        {H_DONE, UI_BUTTON, 0, {6, 222, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
        {H_NOTE,
         UI_LABEL,
         UI_F_RIGHT,
         {52, 224, 184, 12},
         s_hours_note,
         &ui_font_small,
         0,
         NULL,
         UI_A_BOTTOM | UI_A_WIDE},
    };
    static ui_form_t f = {.title = "Hourly Forecast", .widgets = w, .count = 6};
    if (!same_shown() || i < 0 || i >= s_wx->f.ndays) {
        return;
    }
    weather_place_tz(&s_wx->place, &s_hours_tz);
    int32_t first_day = s_wx->f.days[0].day, last_day = s_wx->f.days[s_wx->f.ndays - 1].day;
    s_hours_day = s_wx->f.days[i].day;
    hours_title();
    f.track = -1;
    f.focus = -1;
    ui_form_draw(&f);
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
            continue;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        int step = 0;
        if (e.type == EVT_CTL_SELECT && (e.ctl.id == H_PREV || e.ctl.id == H_NEXT)) {
            step = e.ctl.id == H_PREV ? -1 : 1;
        } else if (e.type == EVT_KEY_DOWN && (e.key.code == KEY_UP || e.key.code == KEY_DOWN)) {
            step = e.key.code == KEY_UP ? -1 : 1;
        } else if ((e.type == EVT_CTL_SELECT && e.ctl.id == H_DONE) ||
                   (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        }
        if (step && s_hours_day + step >= first_day && s_hours_day + step <= last_day) {
            s_hours_day += step;
            hours_title();
            ui_form_draw_widget(&f, H_TITLE);
            ui_form_draw_widget(&f, H_LIST);
            ui_form_draw_widget(&f, H_NOTE);
        }
    }
    evt_post_simple(EVT_REDRAW);
}

/* ---- Alerts ---------------------------------------------------------------------------- */

enum { A_HEAD = 1, A_TEXT, A_SCROLL, A_DONE, A_NEXT };

static int s_alert_i;
static int s_alert_n;

static void alert_head_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t c = fg();
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    const wx_alert_t *a = &s_wx->f.alerts[s_alert_i];
    ui_text_draw_trunc(&ui_font_bold, r.x + 4, r.y + 1, a->event, r.w - 8, c);
    char line[80] = "";
    if (a->ends) {
        dt_t t;
        int64_t l = tz_rule_local(&s_hours_tz, a->ends);
        dt_from_secs(l, &t);
        char tm[16];
        dt_format_time(t.hour, t.min, tm, sizeof(tm));
        snprintf(line, sizeof(line), "Until %s %d, %s",
                 tr(dt_wday_short[dt_weekday(t.year, t.month, t.day)]), t.day, tm);
    }
    if (a->severity != WX_SEV_UNKNOWN) {
        size_t l = strlen(line);
        snprintf(line + l, sizeof(line) - l, "%s%s", l ? " - " : "",
                 wx_severity_name((wx_severity_t)a->severity));
    }
    if (s_alert_n > 1) {
        size_t l = strlen(line);
        snprintf(line + l, sizeof(line) - l, "%s(%d of %d)", l ? "  " : "", s_alert_i + 1,
                 s_alert_n);
    }
    ui_text_draw_trunc(&ui_font_small, r.x + 4, r.y + 16, line, r.w - 8, c);
    ui_text_draw_trunc(&ui_font_small, r.x + 4, r.y + 27, a->area, r.w - 8, c);
    ui_fb_hline(r.x + 4, r.y + r.h - 1, r.w - 8, ui_role(UI_ROLE_FRAME));
}

static void alerts_dialog(void)
{
    static ui_gadget_t head_g = {alert_head_draw, NULL};
    static ui_scroll_t scroll;
    static ui_field_t field = {NULL, WX_ALERT_TEXT, 0, 0, 0, true, false, A_SCROLL};
    static ui_widget_t w[] = {
        {A_HEAD, UI_GADGET, 0, {0, 16, 240, 40}, NULL, NULL, 0, &head_g, UI_A_WIDE},
        {A_TEXT, UI_FIELD, 0, {4, 60, 224, 156}, NULL, NULL, 0, &field, UI_A_FILL},
        {A_SCROLL, UI_SCROLL, 0, {230, 60, 8, 156}, NULL, NULL, 0, &scroll, UI_A_RIGHT | UI_A_TALL},
        {A_DONE, UI_BUTTON, 0, {6, 222, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
        {A_NEXT, UI_BUTTON, 0, {52, 222, 40, 16}, "Next", NULL, 0, NULL, UI_A_BOTTOM},
    };
    static ui_form_t f = {.title = "Weather Alert", .widgets = w, .count = 5};
    int al[WX_ALERTS];
    s_alert_n = alerts_now(al);
    if (s_alert_n == 0) {
        ui_alert(UI_ALERT_INFO, "Weather Alerts",
                 s_wx && s_wx->from == WX_SVC_OWM
                     ? "No alerts in force. OpenWeatherMap does not send alerts."
                     : "No alerts in force for this place.",
                 "OK");
        return;
    }
    weather_place_tz(&s_wx->place, &s_hours_tz);
    int k = 0;
    for (;;) {
        s_alert_i = al[k];
        field.buf = s_wx->f.alerts[s_alert_i].text;
        field.len = (uint16_t)strlen(field.buf);
        field.cursor = 0;
        field.top = 0;
        ui_form_show(&f, A_NEXT, s_alert_n > 1);
        f.track = -1;
        f.focus = -1;
        ui_form_draw(&f);
        ui_form_sync_scrollbars(&f);
        ui_form_draw_widget(&f, A_SCROLL);
        bool next = false, quit = false;
        evt_t e;
        while (!next && !quit && ui_modal_get(&e, -1)) {
            if (e.type == EVT_REDRAW) {
                ui_form_draw(&f);
                continue;
            }
            if (e.type == EVT_KEY_DOWN && (e.key.code == KEY_UP || e.key.code == KEY_DOWN)) {
                ui_widget_t *tw = ui_form_get(&f, A_TEXT);
                int page = tw->r.h / ui_font_std.line_height - 1, lines = ui_field_line_count(tw);
                int top = field.top + (e.key.code == KEY_UP ? -page : page);
                int most = lines - page - 1;
                top = top > most ? most : top;
                field.top = (uint16_t)(top < 0 ? 0 : top);
                ui_form_draw_widget(&f, A_TEXT);
                ui_form_sync_scrollbars(&f);
                ui_form_draw_widget(&f, A_SCROLL);
                continue;
            }
            if (ui_form_handle(&f, &e)) {
                continue;
            }
            if (e.type == EVT_CTL_SELECT && e.ctl.id == A_NEXT) {
                next = true;
            } else if ((e.type == EVT_CTL_SELECT && e.ctl.id == A_DONE) ||
                       (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
                quit = true;
            }
        }
        if (!next) {
            break;
        }
        k = (k + 1) % s_alert_n;
    }
    evt_post_simple(EVT_REDRAW);
}

/* ---- The indoor reading ----------------------------------------------------------------- */

static void env_sample(void)
{
    env_reading_t r;
    if (s_env_has && env_read(&r)) {
        s_env = r;
    }
    s_env_next = hal_time_ms() + ENV_EVERY_MS;
}

static void env_changed(void)
{
    s_env_has = env_module_present() ? env_open_basic() & ENV_HAS_TEMP : 0;
    memset(&s_env, 0, sizeof(s_env));
    if (s_env_has) {
        env_sample();
    }
}

/* The next EVT_NIL: soon while asking, at the next indoor reading otherwise. */
static void schedule(void)
{
    if (s_wx && s_wx->state == WEATHER_BUSY) {
        os_set_timeout(250);
    } else if (s_env_has) {
        uint64_t now = hal_time_ms();
        os_set_timeout(s_env_next > now ? (int32_t)(s_env_next - now) : 0);
    } else {
        os_set_timeout(-1);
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
    schedule();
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
    P_GPS_L,
    P_WATCH_L,
    P_WATCH,
    P_WATCH_HINT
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

/* What the background check does with the service chosen in the dialog. */
static const char *watch_hint_for(wx_service_t s)
{
    return s == WX_SVC_OWM ? "OpenWeatherMap gives no alerts here."
           : s == WX_SVC_METNO
               ? "Every 30 minutes while Wi-Fi is on; MET Norway's alerts cover Norway."
               : "Every 30 minutes while Wi-Fi is on, into the notification list.";
}

bool weather_prefs_dialog(void)
{
    const char *watch_hint;
    static char keys[2][WEATHER_KEY_MAX + 1];
    static char hint[64];
    static char city_text[WX_PLACE + 16];
    static const char *city_items[PLACES_MAX];
    static ui_list_t svc_list = {s_svc_items, 4, 0, 0, NULL};
    static ui_list_t city_list = {city_items, 0, 0, 0, NULL};
    static ui_field_t key_field = {
        .buf = keys[0], .cap = WEATHER_KEY_MAX + 1, .editable = true, .no_words = true};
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
        {P_WATCH_L, UI_LABEL, UI_F_RIGHT, {2, 150, 56, 16}, "Alerts:", &ui_font_bold, 0, NULL},
        {P_WATCH,
         UI_CHECK,
         0,
         {62, 150, 174, 16},
         "Check in the background",
         NULL,
         0,
         NULL,
         UI_A_WIDE},
        {P_WATCH_HINT,
         UI_LABEL,
         0,
         {62, 167, 176, 24},
         "",
         &ui_font_small,
         0,
         NULL,
         UI_A_WIDE,
         UI_S_LABEL_WRAP},
        {P_OK, UI_BUTTON, 0, {6, 220, 40, 16}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
        {P_CANCEL, UI_BUTTON, 0, {52, 220, 50, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    };
    static ui_form_t f = {.title = "Weather Preferences", .widgets = w, .count = 17};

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
    ui_form_get(&f, P_WATCH)->flags = wxwatch_enabled() ? UI_F_ON : 0;
    watch_hint = watch_hint_for(s_svc_of[svc_i]);
    ui_form_get(&f, P_WATCH_HINT)->text = watch_hint;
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
            ui_form_get(&f, P_WATCH_HINT)->text = watch_hint_for(s_svc_of[svc_i]);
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
        wxwatch_set_enabled(ui_form_is_on(&f, P_WATCH));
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
    s_open_day = -1;
    s_open_alert = false;
    env_changed();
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
    schedule();
}

static void wapp_stop(void)
{
    if (s_wx) {
        weather_cancel(s_wx);
    }
    gps_want(false);
    if (s_env_has) {
        env_close();
        s_env_has = 0;
    }
    s_wx = NULL;
}

static bool wapp_net(const evt_t *e);

static void wapp_event(const evt_t *e);

static void wapp_handle(const evt_t *e)
{
    wapp_event(e);
    if (s_wx && e->type != EVT_APP_STOP) {
        if (s_open_day >= 0) {
            int d = s_open_day;
            s_open_day = -1;
            hours_dialog(d);
        }
        if (s_open_alert) {
            s_open_alert = false;
            alerts_dialog();
        }
        schedule();
    }
}

static void wapp_event(const evt_t *e)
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
    if (part_news(e)) {
        if (e->ctl.id == GPS_EV_UPDATE && !s_picked && !s_place.gps && gps_ready()) {
            choose_place(); /* the first fix: the forecast for here */
            ui_form_draw_widget(&s_form, ID_PLACE);
            refresh(false);
        } else if (e->ctl.id == EXP_EV_READY && gps_present() && weather_use_gps()) {
            gps_want(true);
        }
        if (e->ctl.id == EXP_EV_READY || e->ctl.id == EXP_EV_REMOVED) {
            env_changed();
            ui_form_draw_widget(&s_form, ID_STATUS);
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
            }
        }
        if (s_env_has && hal_time_ms() >= s_env_next) {
            env_sample();
            ui_form_draw_widget(&s_form, ID_STATUS);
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
        } else if (e->ctl.id == CMD_HOURS) {
            int today = 0;
            if (same_shown()) {
                int32_t now_day = dt_day_of(tz_now());
                for (int i = 0; i < s_wx->f.ndays; i++) {
                    today = s_wx->f.days[i].day == now_day ? i : today;
                }
            }
            hours_dialog(today);
        } else if (e->ctl.id == CMD_ALERTS) {
            alerts_dialog();
        } else if (e->ctl.id == CMD_ABOUT) {
            ui_alert(UI_ALERT_INFO, "About Weather",
                     "Forecasts over Wi-Fi from MET Norway (CC BY 4.0), the US National Weather "
                     "Service, OpenWeatherMap or Pirate Weather. Tap a day for its hours. The "
                     "last forecast is kept on the card.",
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

/* Weather alerts checked in the background (os/wxwatch.c). */
static const char *weather_bg_label(void)
{
    return wxwatch_enabled() ? "Turn Off Alert Checks" : NULL;
}

static void weather_bg_stop(void)
{
    wxwatch_set_enabled(false);
}

const os_app_t weather_app = {
    .name = "weather",
    .title = "Weather",
    .start = wapp_start,
    .handle = wapp_handle,
    .stop = wapp_stop,
    .draw_icon = icon_weather,
    .categories = PDA_CAT_UTILITIES,
    .settings = weather_prefs_dialog,
    .bg_label = weather_bg_label,
    .bg_stop = weather_bg_stop,
};
