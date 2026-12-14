/*
 * launcher_panel — the quick buttons in the launcher's title row: Wi-Fi, Bluetooth, Do
 * Not Disturb (the bell), airplane mode, sounds. A tap opens the thing's settings, or
 * switches it (airplane mode, Do Not Disturb, colors); holding a button offers the rest. A
 * dark button is on. Only what the device has is there, and of that what the user chose
 * (Options > Quick Buttons..., setting "launch.panel", LP_* bits).
 */
#include <stdio.h>
#include <string.h>

#include "../assets/gen/seticons.h"
#include "apps/bluetooth/bluetooth.h"
#include "apps/launcher/launcher.h"
#include "apps/messages/messages.h"
#include "apps/settings/set_pages.h"
#include "apps/settings/settings.h"
#include "apps/sounds/sounds_app.h"
#include "apps/wifi/wifi.h"
#include "hal.h"
#include "os/air.h"
#include "os/battery.h"
#include "os/bt.h"
#include "os/cell.h"
#include "os/cfg.h"
#include "os/net.h"
#include "os/part.h"
#include "os/sounds.h"
#include "pda.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/form_more.h"
#include "ui/theme.h"

/* Their order in the row; the last ones go when there is no room. */
enum { LP_WIFI, LP_BT, LP_DND, LP_AIR, LP_SOUND, LP_CELL, LP_COLOR, LP_BATTERY, LP_COUNT };

static const char *const k_name[LP_COUNT] = {
    "Wi-Fi", "Bluetooth", "Do Not Disturb", "Airplane Mode", "Sounds", "Cellular", "Colors", "Battery"};

/* All but these two, to keep the row short: the user can add them. */
#define LP_DEFAULT (((1 << LP_COUNT) - 1) & ~(1 << LP_COLOR | 1 << LP_BATTERY))

static bool here(int b)
{
    switch (b) {
    case LP_WIFI:
        return part_src(PDA_FEAT_WIFI) != 0;
    case LP_BT:
        return part_src(PDA_FEAT_BLUETOOTH) != 0;
    case LP_CELL:
        return cell_present();
    case LP_AIR:
        return here(LP_WIFI) || here(LP_BT) || here(LP_CELL) || part_src(PDA_FEAT_MESH) != 0;
    case LP_DND:
        return snd_have() != 0;
    case LP_SOUND:
        return snd_have() || part_src(PDA_FEAT_SPEAKER) || part_src(PDA_FEAT_MICROPHONE);
    case LP_COLOR:
        return hal_lcd_info()->color;
    default:
        return hal_battery_mv() > 0;
    }
}

static int chosen(void)
{
    return (int)cfg_get_int("launch.panel", LP_DEFAULT);
}

static int s_b[LP_COUNT], s_n; /* the buttons shown */

#define CELL_MAX 24 /* the bell, third of them, is in the middle of the row */
#define CELL_MIN 13 /* an icon's width: with a long category name beside them */

int launcher_panel_fit(int w)
{
    s_n = 0;
    for (int b = 0; b < LP_COUNT; b++) {
        if ((chosen() & (1 << b)) && here(b) && (s_n + 1) * CELL_MIN <= w) {
            s_b[s_n++] = b;
        }
    }
    return s_n ? s_n * (w / s_n < CELL_MAX ? w / s_n : CELL_MAX) : 0;
}

static bool is_on(int b)
{
    switch (b) {
    case LP_WIFI:
        return hal_wifi_state() != HAL_WIFI_OFF;
    case LP_BT:
        return hal_bt_state() != HAL_BT_OFF;
    case LP_CELL:
        return cell_on();
    case LP_AIR:
        return air_on();
    case LP_DND:
        return snd_dnd();
    case LP_COLOR:
        return ui_theme_is_color();
    default:
        return false; /* not a switch */
    }
}

static ui_rect_t cell(ui_rect_t r, int i)
{
    int x0 = i * r.w / s_n, x1 = (i + 1) * r.w / s_n;
    return ui_rect(r.x + x0, r.y, x1 - x0, r.h);
}

/* Shows how full it is, and beside it the percentage when there is room. */
static void draw_battery(ui_rect_t c, ui_color_t ink)
{
    int pct = battery_percent();
    char t[12] = "";
    if (pct >= 0) {
        snprintf(t, sizeof(t), "%d%%", pct);
    }
    int tw = ui_text_width(&ui_font_small, t);
    bool text = t[0] && c.w >= 16 + 3 + tw + 4;
    int x = c.x + (c.w - 16 - (text ? tw + 3 : 0)) / 2, y = c.y + (c.h - 9) / 2;
    ui_fb_rect(x, y, 14, 9, ink);
    ui_fb_fill_rect(x + 14, y + 3, 2, 3, ink);
    ui_fb_fill_rect(x + 2, y + 2, pct > 0 ? (pct * 10 + 99) / 100 : 0, 5, ink);
    if (text) {
        ui_text_draw(&ui_font_small, x + 19, ui_text_center_y(&ui_font_small, c.y, c.h), t, ink);
    }
}

void launcher_panel_draw(ui_rect_t r, int pressed)
{
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, bg);
    if (!s_n) {
        return;
    }
    for (int i = 0; i < s_n; i++) {
        ui_rect_t c = cell(r, i);
        int b = s_b[i];
        bool dark = is_on(b) != (i == pressed);
        ui_color_t ink = ui_role(dark ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
        if (dark) {
            ui_fill_round_rect(ui_rect(c.x, c.y + 1, c.w - 1, c.h - 2), 2, ui_role(UI_ROLE_SELECT_BG));
        }
        int x = c.x + (c.w - 16) / 2, y = c.y + (c.h - 16) / 2;
        switch (b) {
        case LP_WIFI:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_WIFI], 16, 16, 2, ink);
            break;
        case LP_BT:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_LINK], 16, 16, 2, ink);
            break;
        case LP_CELL:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_SIGNAL], 16, 16, 2, ink);
            break;
        case LP_AIR:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_PLANE], 16, 16, 2, ink);
            break;
        case LP_DND:
            ui_draw_bell(x + 4, y + 4, is_on(b), ink, ui_role(dark ? UI_ROLE_SELECT_BG : UI_ROLE_FORM_BG));
            break;
        case LP_SOUND:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_SPEAKER], 16, 16, 2, ink);
            break;
        case LP_COLOR:
            ui_fb_bitmap(x, y, k_seticons[SETI_SMALL_SUN], 16, 16, 2, ink);
            break;
        default:
            draw_battery(c, ink);
            break;
        }
    }
}

int launcher_panel_at(ui_rect_t r, int x, int y)
{
    for (int i = 0; i < s_n; i++) {
        ui_rect_t c = cell(r, i);
        if (ui_rect_contains(&c, x, y)) {
            return i;
        }
    }
    return -1;
}

static void open_page(int b)
{
    switch (b) {
    case LP_WIFI:
        settings_open_direct(&wifi_app);
        break;
    case LP_BT:
        settings_open_direct(&bluetooth_app);
        break;
    case LP_CELL:
        os_switch_app(&messages_app);
        break;
    case LP_BATTERY:
        settings_open_direct(&power_app);
        break;
    case LP_COLOR:
        settings_open_direct(&display_app);
        break;
    default:
        settings_open_direct(&sounds_app);
        break;
    }
}

static const char *flip(int b)
{
    bool on = !is_on(b);
    switch (b) {
    case LP_WIFI:
        net_set_enabled(on);
        break;
    case LP_BT:
        bt_set_enabled(on);
        break;
    case LP_CELL:
        if (!on || !air_refuses()) {
            cell_set_on(on);
        }
        break;
    case LP_AIR:
        air_set(on);
        return on ? "Airplane mode: the radios are off." : "Airplane mode is off.";
    case LP_DND:
        snd_set_dnd(on);
        return on ? "Do Not Disturb: alarms are silent too." : NULL;
    default:
        cfg_set_bool("display.color", on);
        ui_theme_set_color(on); /* posts EVT_REDRAW */
        break;
    }
    return NULL;
}

const char *launcher_panel_tap(int i)
{
    int b = s_b[i];
    if (b == LP_AIR || b == LP_DND || b == LP_COLOR) {
        return flip(b);
    }
    open_page(b);
    return NULL;
}

const char *launcher_panel_hold(int i)
{
    enum { M_FLIP, M_OPEN, M_CHOOSE };
    int b = s_b[i], n = 0, what[3];
    const char *items[3];
    char turn[40], open[40];
    if (b != LP_SOUND && b != LP_BATTERY) {
        snprintf(turn, sizeof(turn), is_on(b) ? tr("Turn %s Off") : tr("Turn %s On"), tr(k_name[b]));
        items[n] = turn;
        what[n++] = M_FLIP;
    }
    if (b != LP_AIR) {
        snprintf(open, sizeof(open), "%s...",
                 b == LP_CELL ? "Messages" : b == LP_DND ? "Sounds" : b == LP_COLOR ? "Display"
                 : b == LP_BATTERY                       ? "Power"
                                                         : k_name[b]);
        items[n] = open;
        what[n++] = M_OPEN;
    }
    items[n] = "Choose Buttons...";
    what[n++] = M_CHOOSE;
    int k = ui_row_menu(items, n);
    if (k < 0) {
        return NULL;
    }
    if (what[k] == M_FLIP) {
        return flip(b);
    }
    if (what[k] == M_OPEN) {
        open_page(b);
    } else {
        launcher_panel_choose();
    }
    return NULL;
}

void launcher_panel_choose(void)
{
    enum { P_HINT = 1, P_OK, P_CANCEL, P_FIRST };
    ui_widget_t w[3 + LP_COUNT] = {
        {P_HINT, UI_LABEL, 0, {6, 20, 228, 24},
         "The buttons beside the time. Hold one to see all it can do.", &ui_font_small, 0, NULL,
         UI_A_WIDE, UI_S_LABEL_WRAP},
        {P_OK, UI_BUTTON, 0, {4, 221, 40, 17}, "OK", NULL, 0, NULL, UI_A_BOTTOM},
        {P_CANCEL, UI_BUTTON, 0, {50, 221, 54, 17}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
    };
    int n = 3, y = 48, set = chosen();
    for (int b = 0; b < LP_COUNT; b++) {
        if (here(b)) {
            w[n] = (ui_widget_t){.id = (uint16_t)(P_FIRST + b),
                                 .kind = UI_CHECK,
                                 .flags = (set & (1 << b)) ? UI_F_ON : 0,
                                 .r = ui_rect(10, y, 200, 16),
                                 .text = k_name[b]};
            n++;
            y += 20;
        }
    }
    ui_form_t f = {.title = "Quick Buttons", .widgets = w, .count = n};
    f.track = -1;
    ui_form_draw(&f);
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
            continue;
        }
        if (ui_form_handle(&f, &e) || e.type != EVT_CTL_SELECT) {
            continue;
        }
        if (e.ctl.id >= P_FIRST) {
            int bit = 1 << (e.ctl.id - P_FIRST);
            set = e.ctl.value ? set | bit : set & ~bit;
        } else {
            if (e.ctl.id == P_OK) { /* what isn't here now keeps its choice */
                cfg_set_int("launch.panel", set);
            }
            break;
        }
    }
    ui_form_closed(&f);
    evt_post_simple(EVT_REDRAW);
}
