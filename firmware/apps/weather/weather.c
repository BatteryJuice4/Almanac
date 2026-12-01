/*
 * weather — Weather Station: the Environment Sensor module's readings (temperature,
 * humidity, pressure with its 3-hour trend, CO2), and a graph of the log over the last day
 * or week. Opens when the module is plugged in (its ID names "weather").
 *
 * While open it reads the sensors every ENV_PERIOD_MS and adds a row to the log
 * (PDA/weather.csv, weather_log.h) every LOG_EVERY_MIN minutes. Logging while the app is
 * closed, or the device is off, needs a background timer and an RTC wake (Phase 2; see
 * docs/modules.md): not yet.
 *
 * Settings: "weather.f" (1 = Fahrenheit), "weather.inhg" (1 = inches of mercury).
 */
#include "apps/weather/weather.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/weather/weather_log.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/envsense.h"
#include "os/exp.h"
#include "os/os.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/form.h"
#include "pda.h"

#define TAG            "weather"
#define LOG_EVERY_MIN  15
#define TREND_SECS     (3 * 3600) /* pressure trend over the last 3 hours */
#define TREND_DHPA     10         /* a change of 1.0 hPa or more is rising / falling */
#define MAX_ROWS       1024       /* log rows the graph reads (a week at 15 minutes: 672) */
#define NOW_Y          18
#define NOW_H          86
#define GRAPH_Y        108

enum { ID_NOW = 1, ID_GRAPH, ID_WHAT, ID_DAY, ID_WEEK };
enum { CMD_UNITS_T = 1, CMD_UNITS_P, CMD_CLEAR, CMD_ABOUT };
enum { Q_TEMP, Q_HUMIDITY, Q_PRESSURE, Q_CO2 };

static void now_draw(ui_widget_t *w);
static void graph_draw(ui_widget_t *w);
static ui_gadget_t s_now_g = {now_draw, NULL};
static ui_gadget_t s_graph_g = {graph_draw, NULL};

static const char *const s_what_items[] = {"Temperature", "Humidity", "Pressure", "CO2"};
static ui_list_t s_what_list = {s_what_items, 4, 0, 0, NULL};

static ui_widget_t s_w[] = {
    {ID_NOW, UI_GADGET, 0, {0, NOW_Y, 240, NOW_H}, NULL, NULL, 0, &s_now_g, UI_A_WIDE},
    {ID_GRAPH, UI_GADGET, 0, {4, GRAPH_Y, 232, 106}, NULL, NULL, 0, &s_graph_g, UI_A_FILL},
    {ID_WHAT, UI_POPUP, 0, {4, 221, 100, 16}, "Temperature", NULL, 0, &s_what_list, UI_A_BOTTOM},
    {ID_DAY, UI_PUSH, UI_F_ON, {148, 220, 42, 16}, "Day", NULL, 1, NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_WEEK, UI_PUSH, 0, {192, 220, 44, 16}, "Week", NULL, 1, NULL, UI_A_BOTTOM | UI_A_RIGHT},
};

static const ui_menu_item_t s_opt_items[] = {{CMD_UNITS_T, "Temperature Units...", 0},
                                             {CMD_UNITS_P, "Pressure Units...", 0},
                                             {CMD_CLEAR, "Clear Log...", 0},
                                             {0, NULL, 0},
                                             {CMD_ABOUT, "About Weather", 0}};
static const ui_menu_t s_menus[] = {{"Options", s_opt_items, 5}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static ui_form_t s_form = {
    .title = "Weather",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
    .menu = &s_menubar,
};

static unsigned s_has;        /* what the module can measure; 0 = no module */
static env_reading_t s_now;   /* the latest reading */
static int32_t s_last_co2 = -1;
static int64_t s_next_log;    /* local time the next row is due */
static int s_what = Q_TEMP;
static bool s_week;
static bool s_fahrenheit, s_inhg;
static wlog_row_t *s_rows;    /* the log's end, on the app heap */
static int s_nrows;
static uint64_t s_opened_ms; /* when the sensors were opened (hal_time_ms) */

/* ---- Units ----------------------------------------------------------------------------- */

/* A temperature in tenths of a degree C, in the user's unit, as text ("21.4"). */
static void fmt_temp(int dc, char *out, int cap)
{
    int v = s_fahrenheit ? (dc * 9 + (dc >= 0 ? 2 : -2)) / 5 + 320 : dc;
    snprintf(out, (size_t)cap, "%s%d.%d", v < 0 ? "-" : "", (v < 0 ? -v : v) / 10,
             (v < 0 ? -v : v) % 10);
}

/* Pressure in tenths of a hPa as "1013.2 hPa" or "29.92 inHg". */
static void fmt_press(int dhpa, char *out, int cap)
{
    if (s_inhg) {
        int hundredths = (dhpa * 2953 + 50000) / 100000; /* 1 hPa = 0.02953 inHg */
        snprintf(out, (size_t)cap, "%d.%02d inHg", hundredths / 100, hundredths % 100);
    } else {
        snprintf(out, (size_t)cap, "%d.%d hPa", dhpa / 10, dhpa % 10);
    }
}

/* ---- The log --------------------------------------------------------------------------- */

static int64_t period(void)
{
    return s_week ? 7 * 86400 : 86400;
}

static void load_log(void)
{
    if (!s_rows) {
        s_rows = os_app_alloc(sizeof(wlog_row_t) * MAX_ROWS);
    }
    s_nrows = s_rows && hal_fs_mounted("/sd") ? wlog_load(tz_now() - period(), s_rows, MAX_ROWS)
                                              : 0;
    if (s_nrows < 0) {
        s_nrows = 0;
    }
}

/* -1 falling, 0 steady, 1 rising, 2 not known: the pressure's change over 3 hours, from
 * the log (which always covers at least the last day) and the latest reading. */
static int trend(void)
{
    if (!(s_now.has & ENV_HAS_PRESSURE)) {
        return 2;
    }
    int64_t now = tz_now();
    for (int i = 0; i < s_nrows; i++) {
        const wlog_row_t *r = &s_rows[i];
        if ((r->has & ENV_HAS_PRESSURE) && r->time >= now - TREND_SECS - 900) {
            if (r->time > now - TREND_SECS + 1800) {
                return 2; /* the oldest row near 3 hours ago is too recent */
            }
            int d = (s_now.press_pa + 5) / 10 - r->press_dhpa;
            return d >= TREND_DHPA ? 1 : d <= -TREND_DHPA ? -1 : 0;
        }
    }
    return 2;
}

static void log_if_due(void)
{
    int64_t now = tz_now();
    if (!s_now.has || now < s_next_log || !hal_fs_mounted("/sd")) {
        return;
    }
    if ((s_has & ENV_HAS_CO2) && s_last_co2 < 0 && hal_time_ms() - s_opened_ms < 30000) {
        return; /* the CO2 sensor's first result comes 5 s after it starts: wait for it */
    }
    env_reading_t r = s_now;
    if (s_last_co2 >= 0) {
        r.co2_ppm = s_last_co2;
        r.has |= ENV_HAS_CO2;
    }
    wlog_row_t row;
    wlog_from_reading(&r, now, &row);
    int rc = wlog_append(&row);
    if (rc < 0) {
        LOG_W(TAG, "log: %d", rc);
    }
    s_next_log = now - now % (LOG_EVERY_MIN * 60) + LOG_EVERY_MIN * 60;
    load_log();
    ui_form_draw_widget(&s_form, ID_GRAPH);
}

/* ---- Drawing --------------------------------------------------------------------------- */

static void degree_mark(int x, int y, ui_color_t c) /* a small ring: the fonts have no ° */
{
    ui_fb_hline(x + 1, y, 2, c);
    ui_fb_hline(x + 1, y + 3, 2, c);
    ui_fb_vline(x, y + 1, 2, c);
    ui_fb_vline(x + 3, y + 1, 2, c);
}

static void row_text(ui_rect_t r, int y, const char *label, const char *value)
{
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    ui_text_draw(&ui_font_std, r.x + 8, y, label, fg);
    int w = ui_text_width(&ui_font_bold, value);
    ui_text_draw(&ui_font_bold, r.x + r.w - 8 - w, y, value, fg);
}

static void now_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    if (!s_has) {
        ui_draw_text_centered(&ui_font_bold, ui_rect(r.x, r.y + 18, r.w, 16), "No sensor module", fg);
        ui_draw_text_centered(&ui_font_std, ui_rect(r.x, r.y + 38, r.w, 14),
                              "Plug in the Environment Sensor", fg);
        ui_draw_text_centered(&ui_font_std, ui_rect(r.x, r.y + 52, r.w, 14),
                              "to see readings. The log is below.", fg);
    } else {
        char buf[32];
        if (s_now.has & ENV_HAS_TEMP) {
            fmt_temp((int)((s_now.temp_mc + (s_now.temp_mc >= 0 ? 50 : -50)) / 100), buf,
                     sizeof(buf));
        } else {
            snprintf(buf, sizeof(buf), "--");
        }
        int tw = ui_text_width(&ui_font_large, buf);
        int uw = ui_text_width(&ui_font_large, s_fahrenheit ? "F" : "C");
        int x = r.x + (r.w - tw - 6 - uw) / 2;
        ui_text_draw(&ui_font_large, x, r.y + 2, buf, fg);
        degree_mark(x + tw + 1, r.y + 5, fg);
        ui_text_draw(&ui_font_large, x + tw + 6, r.y + 2, s_fahrenheit ? "F" : "C", fg);

        int y = r.y + 28;
        if (s_has & ENV_HAS_HUMIDITY) {
            if (s_now.has & ENV_HAS_HUMIDITY) {
                snprintf(buf, sizeof(buf), "%d %%", (int)((s_now.rh_mpct + 500) / 1000));
            } else {
                snprintf(buf, sizeof(buf), "--");
            }
            row_text(r, y, "Humidity", buf);
            y += 18;
        }
        if (s_has & ENV_HAS_PRESSURE) {
            static const char *const words[] = {"falling, ", "steady, ", "rising, ", ""};
            char p[20];
            if (s_now.has & ENV_HAS_PRESSURE) {
                fmt_press((int)((s_now.press_pa + 5) / 10), p, sizeof(p));
                snprintf(buf, sizeof(buf), "%s%s", words[trend() + 1], p);
            } else {
                snprintf(buf, sizeof(buf), "--");
            }
            row_text(r, y, "Pressure", buf);
            y += 18;
        }
        if (s_has & ENV_HAS_CO2) {
            if (s_last_co2 >= 0) {
                const char *word = s_last_co2 < 800 ? "fresh" : s_last_co2 < 1200 ? "fair"
                                                                                   : "stuffy";
                snprintf(buf, sizeof(buf), "%s, %d ppm", word, (int)s_last_co2);
            } else {
                snprintf(buf, sizeof(buf), "warming up");
            }
            row_text(r, y, "CO2", buf);
        }
    }
    ui_fb_hline(r.x + 4, r.y + r.h - 2, r.w - 8, ui_role(UI_ROLE_FRAME));
}

/* The chosen quantity of a row in the units it is graphed in (tenths), or false. */
static bool value_of(const wlog_row_t *row, int *out)
{
    switch (s_what) {
    case Q_TEMP:
        if (!(row->has & ENV_HAS_TEMP)) {
            return false;
        }
        *out = s_fahrenheit ? (row->temp_dc * 9) / 5 + 320 : row->temp_dc;
        return true;
    case Q_HUMIDITY:
        *out = row->rh_dpct;
        return (row->has & ENV_HAS_HUMIDITY) != 0;
    case Q_PRESSURE:
        *out = s_inhg ? (row->press_dhpa * 2953 + 5000) / 10000 : row->press_dhpa;
        return (row->has & ENV_HAS_PRESSURE) != 0;
    default:
        *out = row->co2_ppm;
        return (row->has & ENV_HAS_CO2) != 0;
    }
}

/* Axis labels: the value as text in the graph's unit. */
static void fmt_axis(int v, char *out, int cap)
{
    if (s_what == Q_CO2) {
        snprintf(out, (size_t)cap, "%d ppm", v);
    } else if (s_what == Q_PRESSURE && s_inhg) {
        snprintf(out, (size_t)cap, "%d.%02d", v / 100, v % 100);
    } else {
        snprintf(out, (size_t)cap, "%s%d.%d%s", v < 0 ? "-" : "", (v < 0 ? -v : v) / 10,
                 (v < 0 ? -v : v) % 10, s_what == Q_HUMIDITY ? " %" : "");
    }
}

static void graph_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t fg = ui_role(UI_ROLE_TEXT), frame = ui_role(UI_ROLE_FRAME);
    ui_color_t ink = ui_theme_is_color() ? ui_role(UI_ROLE_ACCENT) : fg;
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    int lo = 0, hi = 0, n = 0;
    for (int i = 0; i < s_nrows; i++) {
        int v;
        if (value_of(&s_rows[i], &v)) {
            lo = n == 0 || v < lo ? v : lo;
            hi = n == 0 || v > hi ? v : hi;
            n++;
        }
    }
    int lh = ui_font_small.line_height;
    ui_rect_t plot = ui_rect(r.x + 1, r.y + lh + 1, r.w - 2, r.h - 2 * lh - 3);
    ui_fb_rect(plot.x - 1, plot.y - 1, plot.w + 2, plot.h + 2, frame);
    ui_text_draw(&ui_font_small, r.x, r.y + r.h - lh, s_week ? "7 days ago" : "24 hours ago", fg);
    int nw = ui_text_width(&ui_font_small, "now");
    ui_text_draw(&ui_font_small, r.x + r.w - nw, r.y + r.h - lh, "now", fg);
    if (n == 0) {
        ui_draw_text_centered(&ui_font_std, ui_rect(plot.x, plot.y + plot.h / 2 - 7, plot.w, 14),
                              hal_fs_mounted("/sd") ? "Nothing logged yet" : "No card", fg);
        return;
    }
    /* At least a sensible span, so sensor noise doesn't fill the graph. */
    static const int min_span[] = {20, 50, 20, 100}; /* 2 degrees, 5 %, 2 hPa, 100 ppm */
    int span = s_what == Q_PRESSURE && s_inhg ? 6 : min_span[s_what];
    if (hi - lo < span) {
        int mid = (hi + lo) / 2;
        lo = mid - span / 2;
        hi = lo + span;
    }
    char lab[20], txt[28];
    fmt_axis(hi, lab, sizeof(lab));
    snprintf(txt, sizeof(txt), "top %s", lab);
    ui_text_draw(&ui_font_small, r.x, r.y, txt, fg);
    fmt_axis(lo, lab, sizeof(lab));
    snprintf(txt, sizeof(txt), "bottom %s", lab);
    ui_text_draw(&ui_font_small, r.x + r.w - ui_text_width(&ui_font_small, txt), r.y, txt, fg);

    int64_t now = tz_now(), from = now - period();
    int px = -1, py = 0;
    int64_t pt = 0;
    for (int i = 0; i < s_nrows; i++) {
        int v;
        if (!value_of(&s_rows[i], &v)) {
            continue;
        }
        int x = plot.x + (int)((s_rows[i].time - from) * (plot.w - 1) / period());
        int y = plot.y + plot.h - 1 - (int)((int64_t)(v - lo) * (plot.h - 1) / (hi - lo));
        if (x < plot.x || x >= plot.x + plot.w) {
            continue;
        }
        /* Join points unless a gap of over an hour (or 3 h on the week) lies between. */
        if (px >= 0 && s_rows[i].time - pt <= (s_week ? 3 * 3600 : 3600)) {
            ui_fb_line(px, py, x, y, ink);
        } else {
            ui_fb_set_pixel(x, y, ink);
        }
        px = x;
        py = y;
        pt = s_rows[i].time;
    }
}

/* ---- Reading --------------------------------------------------------------------------- */

static void sample(void)
{
    env_reading_t r;
    if (s_has && env_read(&r)) {
        s_now = r;
        if (r.has & ENV_HAS_CO2) {
            s_last_co2 = r.co2_ppm;
        }
        ui_form_draw_widget(&s_form, ID_NOW);
        log_if_due();
    }
    os_set_timeout(ENV_PERIOD_MS);
}

static void module_changed(void)
{
    s_has = env_module_present() ? env_open() : 0;
    s_opened_ms = hal_time_ms();
    memset(&s_now, 0, sizeof(s_now));
    s_last_co2 = -1;
    ui_form_draw_widget(&s_form, ID_NOW);
    if (s_has) {
        sample();
    }
}

/* ---- App ------------------------------------------------------------------------------- */

static void choose_units(bool temp)
{
    int b = temp ? ui_alert(UI_ALERT_CONFIRM, "Temperature Units", "Show temperatures in:",
                            "Celsius|Fahrenheit|Cancel")
                 : ui_alert(UI_ALERT_CONFIRM, "Pressure Units", "Show pressure in:",
                            "hPa|inHg|Cancel");
    if (b == 0 || b == 1) {
        bool v = b == 1;
        if (temp) {
            s_fahrenheit = v;
        } else {
            s_inhg = v;
        }
        cfg_set_int(temp ? "weather.f" : "weather.inhg", v);
        cfg_save();
    }
    ui_form_draw(&s_form);
}

static void weather_start(void)
{
    s_rows = NULL;
    s_fahrenheit = cfg_get_int("weather.f", 0) != 0;
    s_inhg = cfg_get_int("weather.inhg", 0) != 0;
    s_what = Q_TEMP;
    s_week = false;
    s_what_list.sel = 0;
    s_w[2].text = s_what_items[0];
    s_w[3].flags |= UI_F_ON;
    s_w[4].flags &= (uint8_t)~UI_F_ON;
    load_log();
    /* The next row is due 15 minutes after the last one (at once if that has passed). */
    s_next_log = s_nrows ? s_rows[s_nrows - 1].time + LOG_EVERY_MIN * 60 : 0;
    s_has = 0;
    memset(&s_now, 0, sizeof(s_now));
    s_last_co2 = -1;
    ui_form_draw(&s_form);
    module_changed();
}

static void weather_stop(void)
{
    if (s_has) {
        env_close();
    }
    s_has = 0;
}

static void weather_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_form);
        return;
    }
    if (e->type == EVT_EXP) {
        if (e->ctl.id == EXP_EV_READY || e->ctl.id == EXP_EV_REMOVED) {
            module_changed();
        }
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    switch (e->type) {
    case EVT_NIL:
        sample();
        break;
    case EVT_MENU:
        if (e->ctl.id == CMD_UNITS_T || e->ctl.id == CMD_UNITS_P) {
            choose_units(e->ctl.id == CMD_UNITS_T);
        } else if (e->ctl.id == CMD_CLEAR) {
            if (ui_alert(UI_ALERT_WARNING, "Clear Log",
                         "Delete every logged reading? This cannot be undone.",
                         "Delete|Cancel") == 0) {
                wlog_clear();
                load_log();
            }
            ui_form_draw(&s_form);
        } else if (e->ctl.id == CMD_ABOUT) {
            ui_alert(UI_ALERT_INFO, "Weather",
                     "Readings from the Environment Sensor module. While this app is open, a "
                     "reading is added to PDA/weather.csv on the card every 15 minutes.",
                     "OK");
        }
        break;
    case EVT_POPUP_SELECT:
        if (e->ctl.id == ID_WHAT && e->ctl.value >= 0 && e->ctl.value < 4) {
            s_what = e->ctl.value;
            s_w[2].text = s_what_items[s_what];
            ui_form_draw_widget(&s_form, ID_WHAT);
            ui_form_draw_widget(&s_form, ID_GRAPH);
        }
        break;
    case EVT_CTL_SELECT:
        if ((e->ctl.id == ID_DAY || e->ctl.id == ID_WEEK) && s_week != (e->ctl.id == ID_WEEK)) {
            s_week = e->ctl.id == ID_WEEK;
            load_log();
            ui_form_draw_widget(&s_form, ID_GRAPH);
        }
        break;
    default:
        break;
    }
}

const os_app_t weather_app = {
    .name = "weather",
    .title = "Weather",
    .start = weather_start,
    .handle = weather_handle,
    .stop = weather_stop,
    .draw_icon = icon_weather,
    .categories = PDA_CAT_UTILITIES,
};
