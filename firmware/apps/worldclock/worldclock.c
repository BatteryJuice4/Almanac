/*
 * worldclock — World Clock: the time at home (the device's zone, Settings) and in four
 * other cities, with the day and the difference from home. Tap a city to pick another
 * from the built-in zones (os/tz.h). The cities are saved as "wclock.1" .. "wclock.4",
 * IANA names. Repaints at each minute boundary, never more often.
 */
#include "apps/worldclock/worldclock.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/tz.h"
#include "os/tr.h"
#include "ui/form.h"
#include "pda.h"

#define CITIES   4
#define HOME_Y   18
#define ROW_Y    76
#define ROW_H    35
#define CFG_KEY  "wclock" /* "wclock.1" .. "wclock.4": IANA names */

enum { ID_HOME = 1, ID_ROWS };

static void home_draw(ui_widget_t *w);
static void rows_draw(ui_widget_t *w);
static bool rows_handle(ui_widget_t *w, const evt_t *e);
static ui_gadget_t s_home = {home_draw, NULL};
static bool rows_spot(ui_widget_t *w, int i, ui_rect_t *r);
static ui_gadget_t s_rows = {rows_draw, rows_handle, rows_spot, 0};

static ui_widget_t s_w[] = {
    {ID_HOME, UI_GADGET, 0, {0, HOME_Y, 240, ROW_Y - HOME_Y}, NULL, NULL, 0, &s_home, UI_A_WIDE},
    {ID_ROWS, UI_GADGET, 0, {0, ROW_Y, 240, CITIES * ROW_H}, NULL, NULL, 0, &s_rows, UI_A_WIDE},
};

static ui_form_t s_form = {
    .title = "World Clock",
    .widgets = s_w,
    .count = 2,
};

static int s_city[CITIES];   /* indexes into tz_zones */
static ui_list_t s_list; /* the zone names, built on the app heap when first needed */
static int s_pressed = -1;   /* row under the pen */

/* ---- Cities ---------------------------------------------------------------------------- */

static const char *const s_defaults[CITIES] = {"Europe/London", "Asia/Tokyo",
                                                "Australia/Sydney", "America/New_York"};

static void city_key(int i, char *out, int cap)
{
    snprintf(out, (size_t)cap, CFG_KEY ".%d", i + 1);
}

static void load_cities(void)
{
    for (int i = 0; i < CITIES; i++) {
        char key[16];
        city_key(i, key, sizeof(key));
        int z = tz_find(cfg_get_str(key, s_defaults[i]));
        s_city[i] = z >= 0 ? z : tz_find(s_defaults[i]);
        if (s_city[i] < 0) {
            s_city[i] = 0;
        }
    }
}

static void save_city(int i)
{
    char key[16];
    city_key(i, key, sizeof(key));
    if (!cfg_set_str(key, tz_zones[s_city[i]].id)) {
        LOG_W("wclock", "cannot save %s", key);
    }
    cfg_save();
}

/* ---- Drawing --------------------------------------------------------------------------- */

static void home_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    dt_t t;
    dt_from_secs(tz_now(), &t);
    char tm[16], line[48];
    dt_format_time(t.hour, t.min, tm, sizeof(tm));
    ui_draw_text_centered(&ui_font_large, ui_rect(r.x, r.y + 2, r.w, 24), tm, fg);
    const char *where = tz_device_chosen() ? tz_zones[tz_device_index()].name : "UTC";
    char md[16];
    dt_format_month_day(t.month, t.day, md, sizeof(md));
    snprintf(line, sizeof(line), "%s, %s %s", where, tr(dt_wday_short[t.wday]), md);
    ui_draw_text_centered(&ui_font_std, ui_rect(r.x, r.y + 30, r.w, 16), line, fg);
    ui_fb_hline(r.x + 4, r.y + r.h - 4, r.w - 8, ui_role(UI_ROLE_FRAME));
}

/* "same time", "+9 hours", "-1 hour", "+5:30 hours" */
static void format_diff(int minutes, char *out, int cap)
{
    if (minutes == 0) {
        snprintf(out, (size_t)cap, "%s", tr("same time"));
        return;
    }
    int a = minutes < 0 ? -minutes : minutes;
    char sign = minutes < 0 ? '-' : '+';
    if (a % 60) {
        snprintf(out, (size_t)cap, tr("%c%d:%02d hours"), sign, a / 60, a % 60);
    } else {
        snprintf(out, (size_t)cap, a == 60 ? tr("%c%d hour") : tr("%c%d hours"), sign, a / 60);
    }
}

static void draw_row(int i, bool pressed)
{
    ui_rect_t r = ui_rect(s_w[1].r.x, s_w[1].r.y + i * ROW_H, s_w[1].r.w, ROW_H);
    ui_color_t bg = ui_role(pressed ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG);
    ui_color_t fg = ui_role(pressed ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);

    int64_t utc = hal_rtc_get();
    tz_rule_t rule;
    if (!tz_parse_posix(tz_zones[s_city[i]].posix, &rule)) {
        return;
    }
    int off = tz_offset(&rule, utc);
    int home = tz_offset(tz_device(), utc);
    dt_t t, h;
    dt_from_secs(utc + off * 60, &t);
    dt_from_secs(utc + home * 60, &h);
    int32_t dd = dt_days_from_civil(t.year, t.month, t.day) - dt_days_from_civil(h.year, h.month, h.day);
    const char *day = dd == 0 ? tr("Today") : dd > 0 ? tr("Tomorrow") : tr("Yesterday");

    char diff[28], sub[72], tm[16];
    format_diff(off - home, diff, sizeof(diff));
    snprintf(sub, sizeof(sub), "%s, %s%s", day, diff,
             rule.has_dst && off == rule.dst ? tr(" (summer)") : "");
    ui_text_draw(&ui_font_bold, r.x + 8, r.y + 3, tz_zones[s_city[i]].name, fg);
    ui_text_draw(&ui_font_small, r.x + 8, r.y + 20, sub, fg);
    dt_format_time(t.hour, t.min, tm, sizeof(tm));
    int tw = ui_text_width(&ui_font_large, tm);
    ui_text_draw(&ui_font_large, r.x + r.w - 8 - tw, ui_text_center_y(&ui_font_large, r.y, r.h), tm, fg);
    if (i < CITIES - 1 && !pressed) {
        ui_draw_dotted_hline(r.x + 4, r.y + r.h - 1, r.w - 8, ui_role(UI_ROLE_FRAME));
    }
}

static void rows_draw(ui_widget_t *w)
{
    for (int i = 0; i < CITIES; i++) {
        draw_row(i, i == s_pressed);
    }
    ui_draw_text_centered(&ui_font_small, ui_rect(w->r.x, w->r.y + w->r.h + 6, w->r.w, 11),
                          "Tap a city to change it.", ui_role(UI_ROLE_TEXT));
}

static void pick_city(int i)
{
    if (!s_list.items) {
        const char **items = os_app_alloc((size_t)tz_zone_count * sizeof(char *));
        if (!items) {
            return;
        }
        for (int z = 0; z < tz_zone_count; z++) {
            items[z] = tz_zones[z].name;
        }
        s_list.items = items;
        s_list.count = (int16_t)tz_zone_count;
    }
    s_list.sel = (int16_t)s_city[i];
    int y = ROW_Y + i * ROW_H;
    int pick = ui_popup_list(&s_list, ui_rect(100, y > 120 ? 20 : y, 136, 16), 12);
    if (pick >= 0 && pick != s_city[i]) {
        s_city[i] = pick;
        save_city(i);
    }
    ui_form_draw(&s_form);
}

static bool rows_spot(ui_widget_t *w, int i, ui_rect_t *r)
{
    *r = ui_rect(w->r.x, w->r.y + i * ROW_H, w->r.w, ROW_H);
    return i < CITIES;
}

static bool rows_handle(ui_widget_t *w, const evt_t *e)
{
    if (e->type != EVT_PEN_DOWN && e->type != EVT_PEN_MOVE && e->type != EVT_PEN_UP) {
        return false;
    }
    int row = ui_rect_contains(&w->r, e->pen.x, e->pen.y) ? (e->pen.y - ROW_Y) / ROW_H : -1;
    if (e->type == EVT_PEN_DOWN) {
        s_pressed = row;
    }
    int was = s_pressed;
    if (e->type == EVT_PEN_UP) {
        s_pressed = -1;
        if (was >= 0) {
            draw_row(was, false);
            if (row == was) {
                pick_city(was);
            }
        }
        return true;
    }
    if (was >= 0) {
        draw_row(was, row == was);
    }
    return true;
}

/* ---- App ------------------------------------------------------------------------------- */

static void tick(void)
{
    int64_t into = hal_rtc_get() % 60;
    os_set_timeout((int32_t)((60 - (into < 0 ? into + 60 : into)) * 1000));
}

static void worldclock_start(void)
{
    load_cities();
    s_pressed = -1;
    memset(&s_list, 0, sizeof(s_list)); /* the app heap starts empty each run */
    ui_form_draw(&s_form);
    tick();
}

static void worldclock_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_form);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_NIL) {
        ui_form_draw_widget(&s_form, ID_HOME);
        ui_form_draw_widget(&s_form, ID_ROWS);
        tick();
    }
}

const os_app_t worldclock_app = {
    .name = "worldclock",
    .title = "World Clock",
    .label = "World",
    .start = worldclock_start,
    .handle = worldclock_handle,
    .draw_icon = icon_worldclock,
    .categories = PDA_CAT_UTILITIES,
};
