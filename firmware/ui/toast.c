/*
 * toast.c — short messages with an action (toast.h).
 */
#include "ui/say.h"
#include "ui/toast.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/theme.h"

#define TEXT_MAX   96
#define ACTION_MAX 24
#define MARGIN     4  /* from the screen's sides */
#define ABOVE      26 /* from the app area's bottom: the usual row of buttons stays free */
#define PAD        6

static char s_text[TEXT_MAX], s_action[ACTION_MAX];
static uint16_t s_id, s_last_id;
static uint64_t s_until;
static bool s_shown, s_pressed, s_down_on_action, s_down_on_bar;
static uint16_t s_owed; /* gone under a dialog: its news, once the app has events again */

static ui_rect_t bar_rect(void)
{
    const ui_font_t *fn = &ui_font_std;
    int h = fn->line_height + PAD;
    return ui_rect(MARGIN, ui_app_height() - ABOVE - h, ui_fb_width() - 2 * MARGIN, h);
}

static ui_rect_t action_rect(void)
{
    ui_rect_t b = bar_rect();
    if (!s_action[0]) {
        return ui_rect(b.x + b.w, b.y, 0, b.h);
    }
    int w = ui_text_width(&ui_font_bold, s_action) + 2 * PAD;
    w = w > b.w / 2 ? b.w / 2 : w;
    return ui_rect(b.x + b.w - w, b.y, w, b.h);
}

static void draw(void)
{
    ui_rect_t b = bar_rect(), a = action_rect();
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    ui_color_t bg = ui_role(UI_ROLE_TITLE_BG), fg = ui_role(UI_ROLE_TITLE_TEXT);
    ui_fill_round_rect(b, 3, bg);
    const ui_font_t *fn = &ui_font_std;
    int ty = ui_text_center_y(fn, b.y, b.h);
    ui_text_draw_trunc(fn, b.x + PAD, ty, s_text, a.x - b.x - 2 * PAD, fg);
    if (a.w > 0) {
        if (s_pressed) {
            ui_fill_round_rect(ui_rect(a.x + 2, a.y + 2, a.w - 4, a.h - 4), 2, fg);
        }
        ui_text_draw_trunc(&ui_font_bold, a.x + PAD, ui_text_center_y(&ui_font_bold, a.y, a.h),
                           s_action, a.w - 2 * PAD, s_pressed ? bg : fg);
    }
    ui_fb_set_clip(&old);
}

/* ui_fb_flush's overlay: drawn again when what is under it changed. */
static void overlay(void)
{
    if (!s_shown) {
        return;
    }
    ui_rect_t b = bar_rect();
    for (int y = b.y; y < b.y + b.h; y++) {
        if (ui_fb_row_dirty(y)) {
            draw();
            return;
        }
    }
}

static void post(uint16_t id, int value)
{
    evt_t e = {.type = EVT_TOAST};
    e.ctl.id = id;
    e.ctl.value = (int16_t)value;
    evt_post(&e);
}

static void close_it(int value, bool tell)
{
    if (!s_shown) {
        return;
    }
    s_shown = false;
    s_pressed = false;
    if (tell) {
        post(s_id, value);
    }
    evt_post_simple(EVT_REDRAW);
}

uint16_t ui_toast(const char *text, const char *action, int ms)
{
    close_it(0, true); /* the one before: gone unused */
    snprintf(s_text, sizeof(s_text), "%s", text ? tr_fixed(text) : "");
    snprintf(s_action, sizeof(s_action), "%s", action ? tr_fixed(action) : "");
    ms = ms > 0 ? ms : s_action[0] ? UI_TOAST_MS : UI_TOAST_MS_PLAIN;
    ms = ms > UI_TOAST_MS_MAX ? UI_TOAST_MS_MAX : ms;
    s_id = ++s_last_id ? s_last_id : ++s_last_id; /* never 0 */
    s_until = hal_time_ms() + (uint64_t)ms;
    s_shown = true;
    s_pressed = s_down_on_action = s_down_on_bar = false;
    ui_fb_set_overlay(overlay);
    draw();
    ui_say(s_text); /* the screen reader */
    ui_say_more(s_action);
    return s_id;
}

void ui_toast_hide(void)
{
    close_it(0, false);
}

bool ui_toast_shown(void)
{
    return s_shown;
}

void ui_toast_reset(void)
{
    s_shown = s_pressed = s_down_on_action = s_down_on_bar = false;
    s_owed = 0;
}

void ui_toast_dialog(void)
{
    if (s_shown) {
        s_shown = s_pressed = s_down_on_action = s_down_on_bar = false;
        s_owed = s_id;
    }
}

void ui_toast_post_owed(void)
{
    if (s_owed) {
        post(s_owed, 0);
        s_owed = 0;
        evt_post_simple(EVT_REDRAW);
    }
}

const char *ui_toast_action(void)
{
    return s_shown && s_action[0] ? s_action : NULL;
}

bool ui_toast_key(const evt_t *e)
{
    if (e->type != EVT_KEY_DOWN || e->key.code != KEY_SOFT1 || !ui_toast_action()) {
        return false;
    }
    close_it(1, true);
    return true;
}

bool ui_toast_pen(const evt_t *e)
{
    if (e->type == EVT_PEN_DOWN) {
        s_down_on_action = s_down_on_bar = false;
        if (!s_shown) {
            return false;
        }
        ui_rect_t b = bar_rect(), a = action_rect();
        if (!ui_rect_contains(&b, e->pen.x, e->pen.y)) {
            return false;
        }
        s_down_on_bar = true;
        s_down_on_action = a.w > 0 && ui_rect_contains(&a, e->pen.x, e->pen.y);
        s_pressed = s_down_on_action;
        s_until += 2000; /* not gone while the pen is on it */
        draw();
        return true;
    }
    if (!s_down_on_bar) {
        return false;
    }
    if (!s_shown) {
        s_down_on_bar = false;
        return true;
    }
    ui_rect_t a = action_rect();
    bool on = s_down_on_action && ui_rect_contains(&a, e->pen.x, e->pen.y);
    if (e->type == EVT_PEN_MOVE) {
        if (on != s_pressed) {
            s_pressed = on;
            draw();
        }
        return true;
    }
    if (e->type == EVT_PEN_UP) {
        s_down_on_bar = false;
        close_it(on ? 1 : 0, true);
        return true;
    }
    return false;
}

int32_t ui_toast_wait_ms(void)
{
    if (!s_shown) {
        return -1;
    }
    uint64_t now = hal_time_ms();
    return now >= s_until ? 0 : (int32_t)(s_until - now);
}

void ui_toast_tick(void)
{
    if (s_shown && !s_down_on_bar && hal_time_ms() >= s_until) {
        close_it(0, true);
    }
}
