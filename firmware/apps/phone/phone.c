/*
 * phone — the paired phone and its recent notifications (docs/link.md).
 *
 * Shows whether the phone is connected and lists the last notifications it sent
 * (os/link.c keeps them in memory; they are gone after a restart). Tapping one shows all
 * of it. Pairing a phone is in Settings > Bluetooth.
 */
#include "apps/phone/phone.h"

#include <stdio.h>
#include <string.h>

#include "apps/bluetooth/bluetooth.h"
#include "apps/icons.h"
#include "hal.h"
#include "os/bt.h"
#include "os/dt.h"
#include "os/link.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"
#include "pda.h"

enum { ID_STATUS = 1, ID_LIST, ID_CLEAR, ID_SETUP };

static char s_status[64];
static const char *s_items[LINK_NOTES];
static void draw_note(int index, ui_rect_t r, bool selected);
static void list_note(ui_form_t *f);
static ui_list_t s_list = {.items = s_items, .sel = -1, .draw_item = draw_note};

static ui_widget_t s_w[] = {
    {ID_STATUS, UI_LABEL, 0, {6, 20, 228, 14}, s_status, NULL, 0, NULL, UI_A_WIDE},
    {ID_LIST, UI_LIST, 0, {6, 38, 228, 170}, NULL, NULL, 0, &s_list, UI_A_WIDE | UI_A_TALL},
    {ID_CLEAR, UI_BUTTON, 0, {6, 216, 44, 16}, "Clear", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_SETUP, UI_BUTTON, 0, {56, 216, 70, 16}, "Bluetooth...", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_form = {.title = "Phone", .widgets = s_w, .count = 4, .draw = list_note};

/* "Messages  14:05" on the left in bold, then the title. */
static void draw_note(int index, ui_rect_t r, bool selected)
{
    const link_note_t *n = link_note(index);
    if (!n) {
        return;
    }
    ui_color_t fg = ui_role(selected ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    dt_t t;
    dt_from_secs(tz_local(n->time), &t);
    char when[12];
    dt_format_time(t.hour, t.min, when, sizeof(when));
    int ww = ui_text_width(&ui_font_small, when);
    ui_text_draw(&ui_font_small, r.x + r.w - ww - 6, ui_text_center_y(&ui_font_small, r.y, r.h),
                 when, fg);
    int x = r.x + 2;
    x += ui_text_draw_trunc(&ui_font_bold, x, ty, n->app[0] ? n->app : "Phone", 70, fg) + 6;
    ui_text_draw_trunc(&ui_font_std, x, ty, n->title[0] ? n->title : n->text,
                       r.x + r.w - ww - 12 - x, fg);
}

static void list_note(ui_form_t *f)
{
    (void)f;
    if (link_note_count() == 0) {
        ui_text_draw(&ui_font_std, 12, 44, "No notifications.", ui_role(UI_ROLE_TEXT));
    }
}

static void sync(void)
{
    hal_bt_dev_t ph;
    if (!bt_phone(&ph)) {
        snprintf(s_status, sizeof(s_status), "No phone paired. Pair one in Bluetooth.");
    } else if (hal_bt_phone_state() == HAL_BT_PHONE_CONNECTED) {
        snprintf(s_status, sizeof(s_status), "%.24s is connected.", ph.name);
    } else {
        snprintf(s_status, sizeof(s_status), "%.24s is not connected.", ph.name);
    }
    int n = link_note_count();
    for (int i = 0; i < n; i++) {
        s_items[i] = link_note(i)->title;
    }
    s_list.count = (int16_t)n;
    if (s_list.sel >= n) {
        s_list.sel = -1;
    }
    s_w[2].flags = n ? 0 : UI_F_DISABLED;
}

static void refresh(void)
{
    sync();
    ui_form_draw(&s_form);
}

static void show(int i)
{
    const link_note_t *n = link_note(i);
    if (!n) {
        return;
    }
    char msg[LINK_VALUE_MAX + LINK_NOTE_TEXT + 4];
    if (n->title[0]) {
        snprintf(msg, sizeof(msg), "%s: %s", n->title, n->text);
    } else {
        snprintf(msg, sizeof(msg), "%s", n->text);
    }
    if (strlen(msg) > 150) { /* what the alert holds */
        memcpy(msg + 146, "...", 4);
    }
    ui_alert(UI_ALERT_INFO, n->app[0] ? n->app : "Phone", msg, "OK");
}

static void phone_start(void)
{
    s_list.sel = -1;
    s_list.top = 0;
    s_form.track = -1;
    refresh();
}

static void phone_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW || e->type == EVT_BT) {
        refresh(); /* a notification arrived, or the phone came or went */
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_LST_SELECT && e->ctl.id == ID_LIST) {
        show(e->ctl.value);
        s_list.sel = -1;
        refresh();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_CLEAR) {
        link_note_clear();
        refresh();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_SETUP) {
        os_switch_app(&bluetooth_app);
    }
}

const os_app_t phone_app = {
    .name = "phone",
    .title = "Phone",
    .start = phone_start,
    .handle = phone_handle,
    .draw_icon = icon_phone,
    .categories = PDA_CAT_COMMUNICATION,
};
