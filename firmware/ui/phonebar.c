/* phonebar.c — a phone's status line and soft keys (phonebar.h). */
#include "ui/phonebar.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/call.h"
#include "os/battery.h"
#include "os/cell.h"
#include "os/dt.h"
#include "os/keyborrow.h"
#include "os/keypad.h"
#include "os/notify.h"
#include "os/os.h"
#include "os/sounds.h"
#include "os/statusbar.h"
#include "os/tr.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"
#include "ui/toast.h"

static void (*s_icons)(bool);
static const char *s_names[3]; /* the app's own; [0] NULL: none */
static uint32_t s_status_was, s_soft_was;
static bool s_drawn;

void ui_phonebar_set_icons(void (*fn)(bool))
{
    s_icons = fn;
}

void ui_phonebar_set_names(const char *left, const char *mid, const char *right)
{
    s_names[0] = left;
    s_names[1] = mid;
    s_names[2] = right;
}

/* ---- The soft keys' line ----------------------------------------------------------------- */

static void soft_names(const char *n[3])
{
    const ui_soft_t *s = ui_soft();
    if (s) {
        n[0] = s->left;
        n[1] = s->mid;
        n[2] = s->right;
    } else if (s_names[0] && !ui_modal_open()) {
        memcpy(n, s_names, sizeof(s_names));
    } else {
        ui_form_soft_names(ui_form_active(), &n[0], &n[1], &n[2]);
    }
    if (ui_toast_action() && !ui_modal_open()) {
        n[0] = ui_toast_action(); /* Undo */
    }
    if (keyborrow_has(KEY_SOFT1)) {
        n[0] = ""; /* lent to the app (pda.h revision 73): its name is the app's to draw */
    }
    if (keyborrow_has(KEY_SOFT2)) {
        n[2] = "";
    }
    for (int i = 0; i < 3; i++) {
        n[i] = n[i] ? tr_fixed(n[i]) : "";
    }
    if (keypad_pointer()) {
        n[1] = tr("Tap");
    }
}

static void draw_soft(const char *const n[3])
{
    int y = ui_silk_y(), w = ui_fb_width(), third = w / 3;
    ui_color_t bg = ui_role(UI_ROLE_TITLE_BG), fg = ui_role(UI_ROLE_TITLE_TEXT);
    ui_fb_fill_rect(0, y, w, UI_SOFT_H, bg);
    for (int i = 0; i < 3; i++) {
        const ui_font_t *f = ui_font_fit(&ui_font_bold, n[i], third - 6);
        int tw = ui_text_width(f, n[i]);
        tw = tw > third - 6 ? third - 6 : tw;
        int x = i == 0 ? 5 : i == 1 ? (w - tw) / 2 : w - 5 - tw;
        ui_text_draw_trunc(f, x, ui_text_center_y(f, y, UI_SOFT_H), n[i], third - 6, fg);
    }
}

/* ---- The status line --------------------------------------------------------------------- */

typedef struct {
    int bars; /* 0-4, -1 looking for a network, -2 no modem or off */
    bool wifi, bt, dnd;
    int batt;
    unsigned power;
    const char *mode;
    char time[12];
} status_t;

static void read_status(status_t *s)
{
    memset(s, 0, sizeof(*s));
    s->bars = cell_present() && cell_on() ? cell_bars() : -2;
    s->wifi = hal_wifi_state() == HAL_WIFI_CONNECTED;
    s->bt = hal_bt_state() != HAL_BT_OFF;
    s->dnd = snd_dnd_now() && snd_have();
    s->batt = battery_percent();
    s->power = hal_power_source() & (HAL_PWR_USB | HAL_PWR_WIRELESS);
    s->mode = keypad_mode_label();
    dt_t d;
    dt_from_secs(tz_now(), &d);
    dt_format_time(d.hour, d.min, s->time, sizeof(s->time));
}

static void draw_bars(int x, int y, int bars, ui_color_t c)
{
    for (int i = 0; i < 4; i++) {
        int h = 3 + i * 2, by = y + 9 - h;
        if (i < bars) {
            ui_fb_fill_rect(x + i * 4, by, 3, h, c);
        } else {
            ui_fb_fill_rect(x + i * 4, y + 8, 3, 1, c);
        }
    }
    if (bars < 0) { /* no network */
        ui_fb_line(x + 2, y, x + 8, y + 6, c);
        ui_fb_line(x + 8, y, x + 2, y + 6, c);
    }
}

static void draw_wifi(int x, int y, ui_color_t c)
{
    static const uint8_t k[] = {0x1F, 0x00, 0x60, 0xC0, 0x8E, 0x20, 0x31, 0x80,
                                0x04, 0x00, 0x0A, 0x00, 0x00, 0x00, 0x04, 0x00, 0x04, 0x00};
    ui_fb_bitmap(x, y, k, 11, 9, 2, c);
}

static void draw_status(const status_t *s)
{
    int y = ui_status_y(), w = ui_fb_width(), right = w - 3;
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG), fg = ui_role(UI_ROLE_TEXT);
    const ui_font_t *f = &ui_font_small;
    int ty = ui_text_center_y(f, y, UI_STATUS_H);
    ui_fb_fill_rect(0, y, w, UI_STATUS_H, bg);
    /* from the right: the time, the battery, how letters are typed */
    right -= ui_text_width(f, s->time);
    ui_text_draw(f, right, ty, s->time, fg);
    right -= 22;
    ui_fb_rect(right, y + 4, 15, 9, fg);
    ui_fb_fill_rect(right + 15, y + 7, 2, 3, fg);
    if (s->power) { /* charging: a bolt */
        ui_fb_line(right + 8, y + 5, right + 5, y + 8, fg);
        ui_fb_hline(right + 5, y + 8, 5, fg);
        ui_fb_line(right + 9, y + 8, right + 6, y + 11, fg);
    } else if (s->batt > 0) {
        ui_fb_fill_rect(right + 2, y + 6, (s->batt * 11 + 99) / 100, 5, fg);
    }
    if (s->mode[0]) {
        int mw = ui_text_width(f, s->mode) + 6;
        right -= mw + 4;
        ui_fill_round_rect(ui_rect(right, y + 2, mw, 13), 2, fg);
        ui_text_draw(f, right + 3, ty, s->mode, bg);
    }
    int x = 3;
    if (s->bars > -2) {
        draw_bars(x, y + 4, s->bars, fg);
        x += 19;
    }
    if (s->wifi) {
        draw_wifi(x, y + 4, fg);
        x += 14;
    }
    if (s->dnd) { /* a bell crossed out would be too small: the sign for no entry */
        ui_fill_circle(x + 5, y + 8, 5, fg);
        ui_fb_fill_rect(x + 3, y + 7, 5, 2, bg);
        x += 14;
    }
    for (int i = 0; i < sb_count(); i++) {
        if (!sb_live(i)) {
            continue;
        }
        const sb_item_t *it = sb_get(i);
        int tw = it->icon.text[0] ? ui_text_width(f, it->icon.text) + 2 : 0;
        if (x + 17 + tw > right - 4) {
            break;
        }
        ui_fb_bitmap(x, y, it->icon.bits, 16, 16, 2, fg);
        if (tw) {
            ui_text_draw(f, x + 17, ty, it->icon.text, fg);
        }
        x += 19 + tw;
    }
}

/* ---- Both -------------------------------------------------------------------------------- */

static uint32_t mix(uint32_t h, const void *p, size_t n)
{
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) {
        h = (h ^ b[i]) * 16777619u;
    }
    return h;
}

void ui_phonebar_refresh(void)
{
    const os_app_t *app = os_current_app();
    if (!app || (app->flags & OS_APP_FULLSCREEN) || os_background()) {
        s_drawn = false;
        return;
    }
    static int notes = -1;
    static int64_t minute;
    static bool calling;
    if (s_icons && (notes != notify_count() || calling != call_busy() || minute != tz_now() / 60)) {
        bool news = notes != notify_count();
        calling = call_busy();
        notes = notify_count();
        minute = tz_now() / 60;
        s_icons(news);
    }
    const char *n[3];
    soft_names(n);
    uint32_t h = 2166136261u;
    for (int i = 0; i < 3; i++) {
        h = mix(h, n[i], strlen(n[i]) + 1);
    }
    ui_color_t look[2] = {ui_role(UI_ROLE_TITLE_BG), ui_role(UI_ROLE_TEXT)};
    h = mix(h, look, sizeof(look));
    ui_rect_t old = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    if (!s_drawn || h != s_soft_was) {
        s_soft_was = h;
        draw_soft(n);
    }
    status_t s;
    read_status(&s);
    h = mix(2166136261u, &s, offsetof(status_t, mode));
    h = mix(h, s.mode, strlen(s.mode) + 1);
    h = mix(h, s.time, sizeof(s.time));
    h = mix(h, look, sizeof(look));
    for (int i = 0; i < sb_count(); i++) {
        const pda_title_icon_t *it = &sb_get(i)->icon;
        uint8_t live = sb_live(i);
        h = mix(mix(mix(h, &live, 1), it->bits, sizeof(it->bits)), it->text, strlen(it->text) + 1);
    }
    if (!s_drawn || h != s_status_was) {
        s_status_was = h;
        draw_status(&s);
    }
    ui_fb_set_clip(&old);
    s_drawn = true;
}

void ui_phonebar_draw(void)
{
    s_drawn = false;
    ui_phonebar_refresh();
}

int32_t ui_phonebar_wait_ms(void)
{
    int64_t into = tz_now() % 60;
    return (int32_t)((60 - (into < 0 ? into + 60 : into)) * 1000);
}
