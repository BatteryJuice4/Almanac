/*
 * bluetooth — the Bluetooth screen, opened from Settings.
 *
 * On/Off is the user's choice (os/bt.h) and stays as set when this screen is left. The
 * name is what other Pico PDAs show when beaming. While on, Look lists the Bluetooth
 * devices nearby; Pico PDAs (which can receive beams) are marked. Pairing with other
 * devices (keyboards, phones) comes with the first feature that needs it.
 */
#include "apps/bluetooth/bluetooth.h"

#include <stdio.h>
#include <string.h>

#include "apps/settings/settings.h"
#include "hal.h"
#include "os/bt.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

enum {
    ID_BT_L = 1,
    ID_ON,
    ID_OFF,
    ID_NAME_L,
    ID_NAME,
    ID_STATUS,
    ID_NEAR_L,
    ID_LIST,
    ID_DONE,
    ID_LOOK
};

static hal_bt_dev_t s_devs[HAL_BT_SCAN_MAX];
static const char *s_items[HAL_BT_SCAN_MAX];
static int s_count;
static bool s_looked; /* a scan finished since this screen opened */
static char s_status[64];
static char s_name[HAL_BT_NAME_MAX + 1];

static void draw_dev(int index, ui_rect_t r, bool selected);
static void list_note(ui_form_t *f);
static ui_list_t s_list = {.items = s_items, .sel = -1, .draw_item = draw_dev};
static ui_field_t s_field = {.buf = s_name, .cap = sizeof(s_name), .editable = true};

static ui_widget_t s_w[] = {
    {ID_BT_L, UI_LABEL, 0, {6, 21, 72, 16}, "Bluetooth:", &ui_font_bold, 0, NULL},
    {ID_ON, UI_PUSH, 0, {80, 20, 40, 16}, "On", NULL, 1, NULL},
    {ID_OFF, UI_PUSH, 0, {119, 20, 40, 16}, "Off", NULL, 1, NULL},
    {ID_NAME_L, UI_LABEL, 0, {6, 44, 72, 14}, "Name:", &ui_font_bold, 0, NULL},
    {ID_NAME, UI_FIELD, 0, {80, 44, 154, 14}, NULL, NULL, 0, &s_field},
    {ID_STATUS, UI_LABEL, 0, {6, 64, 228, 11}, s_status, &ui_font_small, 0, NULL},
    {ID_NEAR_L, UI_LABEL, 0, {6, 80, 100, 14}, "Nearby:", &ui_font_bold, 0, NULL},
    {ID_LIST, UI_LIST, 0, {6, 96, 228, 112}, NULL, NULL, 0, &s_list},
    {ID_DONE, UI_BUTTON, 0, {6, 216, 40, 16}, "Done", NULL, 0, NULL},
    {ID_LOOK, UI_BUTTON, 0, {52, 216, 40, 16}, "Look", NULL, 0, NULL},
};

static ui_form_t s_form = {.title = "Bluetooth",
                           .widgets = s_w,
                           .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
                           .draw = list_note};

/* Name on the left; "Pico PDA" tag and signal bars on the right. */
static void draw_dev(int index, ui_rect_t r, bool selected)
{
    const hal_bt_dev_t *d = &s_devs[index];
    ui_color_t fg = ui_role(selected ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    ui_text_draw_trunc(&ui_font_std, r.x + 2, ty, d->name[0] ? d->name : "(no name)",
                       r.w - (d->pda ? 70 : 22), fg);
    if (d->pda) {
        int sy = ui_text_center_y(&ui_font_small, r.y, r.h);
        ui_text_draw(&ui_font_small, r.x + r.w - 62, sy, "Pico PDA", fg);
    }
    int bars = d->rssi >= -60 ? 4 : d->rssi >= -70 ? 3 : d->rssi >= -80 ? 2 : 1;
    int bx = r.x + r.w - 16, base = r.y + r.h - 2;
    for (int i = 0; i < 4; i++) {
        int h = 2 + i * 2;
        if (i < bars) {
            ui_fb_fill_rect(bx + i * 3, base - h, 2, h, fg);
        } else {
            ui_fb_hline(bx + i * 3, base - 1, 2, fg);
        }
    }
}

static void list_note(ui_form_t *f)
{
    (void)f;
    if (s_count > 0) {
        return;
    }
    int st = hal_bt_state();
    const char *note = st == HAL_BT_OFF        ? "Bluetooth is off."
                       : st == HAL_BT_SCANNING ? ""
                       : s_looked              ? "Nothing found."
                                               : "Tap Look to see what is nearby.";
    ui_text_draw(&ui_font_std, 12, 102, note, ui_role(UI_ROLE_TEXT));
}

static void sync(void)
{
    int st = hal_bt_state();
    bool on = st != HAL_BT_OFF;
    s_w[1].flags = on ? UI_F_ON : 0;
    s_w[2].flags = on ? 0 : UI_F_ON;
    s_w[9].flags = st == HAL_BT_READY ? 0 : UI_F_DISABLED;
    if (!on) {
        s_count = 0;
        s_list.count = 0;
        s_looked = false;
    }
    switch (st) {
    case HAL_BT_OFF:
        snprintf(s_status, sizeof(s_status), "Off.");
        break;
    case HAL_BT_STARTING:
        snprintf(s_status, sizeof(s_status), "Starting...");
        break;
    case HAL_BT_SCANNING:
        snprintf(s_status, sizeof(s_status), "Looking around...");
        break;
    case HAL_BT_SENDING:
        snprintf(s_status, sizeof(s_status), "Beaming...");
        break;
    default:
        snprintf(s_status, sizeof(s_status), "On. Other Pico PDAs can beam to this one.");
        break;
    }
}

static void refresh(void)
{
    sync();
    ui_form_draw(&s_form);
}

static void save_name(void)
{
    if (strcmp(s_name, bt_name()) != 0) {
        bt_set_name(s_name);
        snprintf(s_name, sizeof(s_name), "%s", bt_name()); /* blank became the default */
    }
}

static void scan_done(void)
{
    s_count = hal_bt_devices(s_devs, HAL_BT_SCAN_MAX);
    for (int i = 0; i < s_count; i++) {
        s_items[i] = s_devs[i].name;
    }
    s_list.count = (int16_t)s_count;
    s_list.top = 0;
    s_list.sel = -1;
    s_looked = true;
}

static void bt_start(void)
{
    s_count = 0;
    s_list.count = 0;
    s_list.sel = -1;
    s_looked = false;
    s_form.track = -1;
    s_form.focus = 0;
    ui_field_set_text(&s_form, ID_NAME, bt_name());
    refresh();
}

static void bt_stop(void)
{
    save_name();
}

static void bt_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        refresh();
        return;
    }
    if (e->type == EVT_BT) {
        if (e->ctl.id == HAL_BT_EV_SCAN) {
            scan_done();
        }
        refresh();
        return;
    }
    if (e->type == EVT_CHAR && e->key.code == '\n' && s_form.focus == ID_NAME) {
        save_name();
        s_form.focus = 0;
        refresh();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT) {
        switch (e->ctl.id) {
        case ID_ON:
            save_name();
            bt_set_enabled(true);
            refresh();
            break;
        case ID_OFF:
            bt_set_enabled(false);
            refresh();
            break;
        case ID_DONE:
            os_switch_app(&settings_app);
            break;
        case ID_LOOK:
            save_name();
            s_count = 0;
            s_list.count = 0;
            hal_bt_scan(false);
            refresh();
            break;
        default:
            break;
        }
    }
}

/* stop() only saves the name: leaving keeps Bluetooth as the user set it. */
const os_app_t bluetooth_app = {
    .name = "bluetooth",
    .title = "Bluetooth",
    .start = bt_start,
    .handle = bt_handle,
    .stop = bt_stop,
    .flags = OS_APP_HIDDEN,
};
