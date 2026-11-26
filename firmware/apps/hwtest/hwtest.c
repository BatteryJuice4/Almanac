/*
 * hwtest — the Phase 1 hardware test (CLAUDE.md §7: "a test app shows touch coordinates,
 * button names, time, and battery % on the real display").
 *
 * Full screen, so every button (power and the silkscreen too) and every tap reaches it;
 * it never turns off by itself. The pen leaves a trace (a dot at each sample) wherever it
 * goes, to check the touch calibration and linearity across the panel (the silkscreen
 * area included). Done (top right) goes
 * back to the launcher. All values come through the HAL, so it runs the same in the
 * simulator.
 */
#include "apps/hwtest/hwtest.h"

#include <stdio.h>

#include "hal.h"
#include "os/battery.h"
#include "os/dt.h"
#include "os/light.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/theme.h"

#define LINE   16
#define TEXT_X 6
#define VAL_X  72
#define TOP    24 /* first line, under the title */
#define DONE_W 44

enum { L_TOUCH, L_BUTTON, L_TIME, L_DATE, L_BATTERY, L_POWER, L_WHEEL, L_COUNT };

static int s_px = -1, s_py = -1;
static bool s_pen;
static int s_key = KEY_NONE;
static bool s_key_down;

static ui_rect_t done_rect(void)
{
    return ui_rect(ui_fb_width() - DONE_W - 4, 2, DONE_W, 18);
}

static int text_bottom(void)
{
    return TOP + L_COUNT * LINE + 14;
}

static void value(int line, char *out, int cap)
{
    switch (line) {
    case L_TOUCH:
        if (s_px < 0) {
            snprintf(out, (size_t)cap, "tap anywhere");
        } else {
            snprintf(out, (size_t)cap, "%d, %d %s", s_px, s_py, s_pen ? "(down)" : "(up)");
        }
        break;
    case L_BUTTON:
        if (s_key == KEY_NONE) {
            snprintf(out, (size_t)cap, "press any button");
        } else {
            snprintf(out, (size_t)cap, "%s %s", evt_key_name((evt_key_t)s_key),
                     s_key_down ? "(down)" : "(up)");
        }
        break;
    case L_TIME:
    case L_DATE: {
        dt_t t;
        dt_from_secs(tz_now(), &t);
        if (line == L_TIME) {
            snprintf(out, (size_t)cap, "%02d:%02d:%02d", t.hour, t.min, t.sec);
        } else {
            dt_format_date_wday(t.year, t.month, t.day, out, cap);
        }
        break;
    }
    case L_BATTERY: {
        int mv = hal_battery_mv(), pct = battery_percent();
        if (mv < 0) {
            snprintf(out, (size_t)cap, "no reading");
        } else {
            snprintf(out, (size_t)cap, "%d.%02d V, %d%%", mv / 1000, (mv % 1000 + 5) / 10 % 100,
                     pct);
        }
        break;
    }
    case L_POWER: {
        unsigned p = hal_power_source();
        snprintf(out, (size_t)cap, "%s%s%s%s%s", p & HAL_PWR_USB ? "USB " : "",
                 p & HAL_PWR_WIRELESS ? "pad " : "", p & HAL_PWR_CHARGING ? "charging" : "",
                 p & HAL_PWR_FULL ? "full" : "",
                 p & HAL_PWR_FAULT ? "FAULT" : (p ? "" : "battery"));
        break;
    }
    case L_WHEEL: {
        int w = hal_wheel_level();
        if (w < 0) {
            snprintf(out, (size_t)cap, "none, light %d%%", light_level());
        } else {
            snprintf(out, (size_t)cap, "%d%%, light %d%%", w, light_level());
        }
        break;
    }
    default:
        out[0] = '\0';
    }
}

static void draw_line(int line)
{
    static const char *const labels[L_COUNT] = {
        "Touch:", "Button:", "Time:", "Date:", "Battery:", "Power:", "Wheel:"};
    int y = TOP + line * LINE;
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG), t = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(0, y, ui_fb_width(), LINE, bg);
    ui_text_draw(&ui_font_bold, TEXT_X, y + 2, labels[line], t);
    char v[48];
    value(line, v, sizeof(v));
    ui_text_draw_trunc(&ui_font_std, VAL_X, y + 2, v, ui_fb_width() - VAL_X - 2, t);
}

static void draw(void)
{
    int w = ui_fb_width(), h = ui_fb_height();
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG), t = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(0, 0, w, h, bg);
    ui_text_draw(&ui_font_bold, TEXT_X, 4, "Hardware Test", t);
    ui_rect_t d = done_rect();
    ui_fb_fill_rect(d.x, d.y, d.w, 1, t);
    ui_fb_fill_rect(d.x, d.y + d.h - 1, d.w, 1, t);
    ui_fb_fill_rect(d.x, d.y, 1, d.h, t);
    ui_fb_fill_rect(d.x + d.w - 1, d.y, 1, d.h, t);
    ui_draw_text_centered(&ui_font_std, d, "Done", t);
    for (int i = 0; i < L_COUNT; i++) {
        draw_line(i);
    }
    ui_text_draw(&ui_font_small, TEXT_X, TOP + L_COUNT * LINE + 2,
                 "Draw anywhere to check the touch screen.", t);
    ui_fb_fill_rect(0, text_bottom(), w, 1, t);
}

static void tick(void)
{
    os_set_timeout((int32_t)(1000 - hal_time_ms() % 1000)); /* on the next second */
}

static void ht_start(void)
{
    s_px = s_py = -1;
    s_pen = false;
    s_key = KEY_NONE;
    draw();
    tick();
}

static bool in_rect(ui_rect_t r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static void ht_handle(const evt_t *e)
{
    switch (e->type) {
    case EVT_PEN_DOWN:
        if (in_rect(done_rect(), e->pen.x, e->pen.y)) {
            os_switch_app(os_home());
            return;
        }
        /* fall through */
    case EVT_PEN_MOVE:
    case EVT_PEN_UP:
        if (e->type != EVT_PEN_DOWN && s_pen && s_py > text_bottom() + 1 &&
            e->pen.y > text_bottom() + 1) {
            ui_fb_line(s_px, s_py, e->pen.x, e->pen.y, ui_role(UI_ROLE_ACCENT)); /* the trace */
        }
        s_px = e->pen.x;
        s_py = e->pen.y;
        s_pen = e->type != EVT_PEN_UP;
        if (s_py > text_bottom() + 1) {
            ui_fill_circle(s_px, s_py, 1, ui_role(UI_ROLE_ACCENT)); /* each sample */
        }
        draw_line(L_TOUCH);
        break;
    case EVT_KEY_DOWN:
    case EVT_KEY_UP:
        s_key = e->key.code;
        s_key_down = e->type == EVT_KEY_DOWN;
        draw_line(L_BUTTON);
        break;
    case EVT_POWER:
        draw_line(L_BATTERY);
        draw_line(L_POWER);
        break;
    case EVT_WHEEL:
        draw_line(L_WHEEL);
        break;
    case EVT_NIL:
        draw_line(L_TIME);
        draw_line(L_DATE);
        tick();
        break;
    case EVT_REDRAW:
        draw();
        break;
    default:
        break;
    }
}

const os_app_t hwtest_app = {
    .name = "hwtest",
    .title = "Hardware Test",
    .start = ht_start,
    .handle = ht_handle,
    .flags = OS_APP_HIDDEN | OS_APP_FULLSCREEN | OS_APP_LOCKED | OS_APP_STAY_AWAKE,
};
