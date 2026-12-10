/*
 * wifi — the Wi-Fi screen, opened from Settings.
 *
 * On/Off is the user's choice (os/net.h): it stays as set when this screen is left, and
 * survives restarts. While on, the screen lists the networks around; picking one and
 * Connect joins it (asking for the password of a secured one). Networks joined here are
 * remembered (up to 8, os/net.h), and the OS joins the strongest of them in range
 * whenever the radio comes up; Wi-Fi ▸ Remembered Networks... lists them and forgets
 * one. Set Clock asks an internet time server and sets the RTC.
 */
#include "apps/wifi/wifi.h"

#include <stdio.h>
#include <string.h>

#include "apps/settings/settings.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/dt.h"
#include "os/net.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"
#include "pda.h"

enum {
    ID_WIFI_L = 1,
    ID_ON,
    ID_OFF,
    ID_STATUS_L,
    ID_STATUS,
    ID_DETAIL,
    ID_NETS_L,
    ID_LIST,
    ID_DONE,
    ID_SCAN,
    ID_CONNECT,
    ID_CLOCK
};
enum { CMD_SAVED = 1 };

static hal_wifi_net_t s_nets[HAL_WIFI_SCAN_MAX];
static const char *s_items[HAL_WIFI_SCAN_MAX];
static int s_count;
static char s_status[48], s_detail[48];
static char s_join_ssid[HAL_WIFI_SSID_MAX + 1], s_join_pass[HAL_WIFI_PASS_MAX + 1];
static bool s_manual; /* a join the user started here: report failures */

static void draw_net(int index, ui_rect_t r, bool selected);
static void list_note(ui_form_t *f);
static ui_list_t s_list = {.items = s_items, .sel = -1, .draw_item = draw_net};

static ui_widget_t s_w[] = {
    {ID_WIFI_L, UI_LABEL, 0, {6, 21, 50, 16}, "Wi-Fi:", &ui_font_bold, 0, NULL},
    {ID_ON, UI_PUSH, 0, {58, 20, 40, 16}, "On", NULL, 1, NULL},
    {ID_OFF, UI_PUSH, 0, {97, 20, 40, 16}, "Off", NULL, 1, NULL},
    {ID_STATUS_L, UI_LABEL, 0, {6, 42, 50, 14}, "Status:", &ui_font_bold, 0, NULL},
    {ID_STATUS, UI_LABEL, 0, {58, 42, 178, 14}, s_status, NULL, 0, NULL, UI_A_WIDE},
    {ID_DETAIL, UI_LABEL, 0, {58, 56, 178, 11}, s_detail, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_NETS_L, UI_LABEL, 0, {6, 70, 100, 14}, "Networks:", &ui_font_bold, 0, NULL},
    {ID_LIST, UI_LIST, 0, {6, 86, 228, 122}, NULL, NULL, 0, &s_list, UI_A_WIDE | UI_A_TALL},
    {ID_DONE, UI_BUTTON, 0, {6, 216, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_SCAN, UI_BUTTON, 0, {52, 216, 40, 16}, "Scan", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CONNECT, UI_BUTTON, 0, {98, 216, 74, 16}, "Connect", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_CLOCK, UI_BUTTON, 0, {178, 216, 56, 16}, "Set Clock", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
};

static const ui_menu_item_t s_wifi_items[] = {{CMD_SAVED, "Remembered Networks...", 'R'}};
static const ui_menu_t s_menus[] = {{"Wi-Fi", s_wifi_items, 1}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static ui_form_t s_form = {.title = "Wi-Fi",
                           .widgets = s_w,
                           .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
                           .menu = &s_menubar,
                           .draw = list_note};

/* ---- Drawing --------------------------------------------------------------------------- */

/* Name on the left; padlock and signal bars on the right. */
static void draw_net(int index, ui_rect_t r, bool selected)
{
    const hal_wifi_net_t *n = &s_nets[index];
    ui_color_t fg = ui_role(selected ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    char now[HAL_WIFI_SSID_MAX + 1];
    bool here = hal_wifi_state() == HAL_WIFI_CONNECTED && hal_wifi_ssid(now, sizeof(now)) &&
                !strcmp(n->ssid, now);
    int x = r.x + 2;
    if (here) {
        ui_draw_check(x, r.y + r.h / 2 - 3, fg); /* the network we are on */
    }
    ui_text_draw_trunc(&ui_font_std, x + 10, ty, n->ssid, r.w - 46, fg);
    /* Signal: 4 bars, -55 dBm or better = all. */
    int bars = n->rssi >= -55 ? 4 : n->rssi >= -65 ? 3 : n->rssi >= -75 ? 2 : 1;
    int bx = r.x + r.w - 16, base = r.y + r.h - 2;
    for (int i = 0; i < 4; i++) {
        int h = 2 + i * 2;
        if (i < bars) {
            ui_fb_fill_rect(bx + i * 3, base - h, 2, h, fg);
        } else {
            ui_fb_hline(bx + i * 3, base - 1, 2, fg);
        }
    }
    if (n->secure) { /* padlock */
        int lx = r.x + r.w - 26, ly = r.y + r.h / 2 - 3;
        ui_fb_rect(lx + 1, ly - 3, 4, 4, fg);
        ui_fb_fill_rect(lx, ly, 6, 5, fg);
    }
}

/* A line inside the empty list saying why it is empty. */
static void list_note(ui_form_t *f)
{
    (void)f;
    if (s_count > 0) {
        return;
    }
    int st = hal_wifi_state();
    const char *note = st == HAL_WIFI_OFF                                   ? "Wi-Fi is off."
                       : st == HAL_WIFI_STARTING || st == HAL_WIFI_SCANNING ? ""
                                                                            : "No networks found.";
    ui_text_draw(&ui_font_std, 12, 92, note, ui_role(UI_ROLE_TEXT));
}

static void set_status(const char *status, const char *detail)
{
    snprintf(s_status, sizeof(s_status), "%s", status);
    snprintf(s_detail, sizeof(s_detail), "%s", detail ? detail : "");
}

static void show_state(void)
{
    char ssid[HAL_WIFI_SSID_MAX + 1] = "", a[40], line[48], addr[48];
    bool has_ssid = hal_wifi_ssid(ssid, sizeof(ssid));
    switch (hal_wifi_state()) {
    case HAL_WIFI_OFF:
        set_status("Off", NULL);
        break;
    case HAL_WIFI_STARTING:
        set_status("Starting...", NULL);
        break;
    case HAL_WIFI_SCANNING:
        set_status("Looking for networks...", NULL);
        break;
    case HAL_WIFI_CONNECTING:
        snprintf(line, sizeof(line), "Joining %s...", has_ssid ? ssid : "");
        set_status(line, NULL);
        break;
    case HAL_WIFI_CONNECTED:
        snprintf(line, sizeof(line), "Connected to %s", ssid);
        if (hal_wifi_address(a, sizeof(a))) {
            snprintf(addr, sizeof(addr), "Address %s", a);
            set_status(line, addr);
        } else {
            set_status(line, NULL);
        }
        break;
    default:
        set_status("On, not connected", NULL);
        break;
    }
}

static void sync_widgets(void)
{
    int st = hal_wifi_state();
    bool on = st != HAL_WIFI_OFF;
    bool connected = st == HAL_WIFI_CONNECTED;
    bool idle = st == HAL_WIFI_READY || connected;
    s_w[1].flags = on ? UI_F_ON : 0;
    s_w[2].flags = on ? 0 : UI_F_ON;
    if (!on) {
        s_count = 0;
        s_list.count = 0;
        s_list.sel = -1;
    }
    s_w[9].flags = idle ? 0 : UI_F_DISABLED; /* Scan */
    s_w[10].text = connected ? "Disconnect" : "Connect";
    s_w[10].flags = idle && (connected || s_list.sel >= 0) ? 0 : UI_F_DISABLED;
    s_w[11].flags = connected ? 0 : UI_F_DISABLED; /* Set Clock */
}

static void refresh(void)
{
    show_state();
    sync_widgets();
    ui_form_draw(&s_form);
}

/* ---- Password dialog ------------------------------------------------------------------- */

enum { ID_P_TEXT = 1, ID_P_LABEL, ID_P_FIELD, ID_P_OK, ID_P_CANCEL };

static char s_pw_prompt[64];
static char s_pw_buf[HAL_WIFI_PASS_MAX + 1];
static ui_field_t s_pw_field = {
    .buf = s_pw_buf, .cap = sizeof(s_pw_buf), .editable = true, .no_words = true};
static ui_widget_t s_pw_w[] = {
    {ID_P_TEXT, UI_LABEL, 0, {6, 28, 228, 14}, s_pw_prompt, NULL, 0, NULL, UI_A_WIDE},
    {ID_P_LABEL, UI_LABEL, 0, {6, 50, 76, 14}, "Password:", &ui_font_bold, 0, NULL},
    {ID_P_FIELD, UI_FIELD, 0, {84, 50, 150, 14}, NULL, NULL, 0, &s_pw_field, UI_A_WIDE},
    {ID_P_OK, UI_BUTTON, 0, {6, 216, 60, 16}, "Connect", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_P_CANCEL, UI_BUTTON, 0, {72, 216, 56, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_pw_form = {.title = "Wi-Fi Password", .widgets = s_pw_w, .count = 5};

/* Asks for `ssid`'s password into s_join_pass. False if cancelled. */
static bool ask_password(const char *ssid, const char *initial)
{
    /* Save first: setting the field draws it at once. */
    bool saved = ui_fb_save_rows(0, ui_app_height() - 1);
    snprintf(s_pw_prompt, sizeof(s_pw_prompt), "Network: %s", ssid);
    ui_field_set_text(&s_pw_form, ID_P_FIELD, initial);
    s_pw_form.focus = ID_P_FIELD;
    s_pw_form.track = -1;
    ui_form_draw(&s_pw_form);
    evt_t e;
    bool ok = false, done = false;
    while (!done && ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&s_pw_form);
        } else if (e.type == EVT_CHAR && e.key.code == '\n') {
            ok = done = true;
        } else if (ui_form_handle(&s_pw_form, &e)) {
            /* typed or tapped */
        } else if (e.type == EVT_CTL_SELECT) {
            ok = e.ctl.id == ID_P_OK;
            done = ok || e.ctl.id == ID_P_CANCEL;
        }
        /* EVT_WIFI meanwhile: the state is re-read when the dialog closes. */
    }
    if (saved) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
    if (ok) {
        snprintf(s_join_pass, sizeof(s_join_pass), "%s", s_pw_buf);
    }
    memset(s_pw_buf, 0, sizeof(s_pw_buf));
    return ok;
}

/* ---- Actions --------------------------------------------------------------------------- */

static void connect_selected(void)
{
    if (s_list.sel < 0 || s_list.sel >= s_count) {
        return;
    }
    const hal_wifi_net_t *n = &s_nets[s_list.sel];
    snprintf(s_join_ssid, sizeof(s_join_ssid), "%s", n->ssid);
    s_join_pass[0] = '\0';
    if (n->secure) {
        char initial[HAL_WIFI_PASS_MAX + 1] = "";
        net_saved_password(n->ssid, initial, sizeof(initial));
        bool ok = ask_password(n->ssid, initial);
        memset(initial, 0, sizeof(initial));
        if (!ok) {
            refresh();
            return;
        }
    }
    s_manual = true;
    net_connect(s_join_ssid, s_join_pass);
    memset(s_join_pass, 0, sizeof(s_join_pass));
    refresh();
}

static void scan_done(void)
{
    s_count = hal_wifi_networks(s_nets, HAL_WIFI_SCAN_MAX);
    char now[HAL_WIFI_SSID_MAX + 1];
    bool on = hal_wifi_ssid(now, sizeof(now));
    /* Selected: the network we are on, else the strongest remembered one. */
    size_t mark = os_app_heap_mark();
    net_saved_t *saved = on ? NULL : os_app_alloc(NET_SAVED_MAX * sizeof(*saved));
    int n_saved = saved ? net_saved_list(saved, NET_SAVED_MAX) : 0;
    int sel = -1;
    for (int i = 0; i < s_count; i++) {
        s_items[i] = s_nets[i].ssid;
        bool pick = on && !strcmp(s_nets[i].ssid, now);
        for (int m = 0; m < n_saved && !pick; m++) {
            pick = !strcmp(s_nets[i].ssid, saved[m].ssid);
        }
        if (pick && sel < 0) {
            sel = i;
        }
    }
    if (saved) {
        memset(saved, 0, NET_SAVED_MAX * sizeof(*saved));
    }
    os_app_heap_release(mark);
    s_list.count = (int16_t)s_count;
    s_list.top = 0;
    s_list.sel = (int16_t)sel;
}

static void connect_done(int rc)
{
    if (!s_manual) {
        return; /* the OS or the HAL rejoining by itself: no alert */
    }
    s_manual = false;
    if (rc == HAL_WIFI_OK) {
        return;
    }
    char msg[96];
    if (rc == HAL_WIFI_E_AUTH) {
        snprintf(msg, sizeof(msg), "The password for %s is not right.", s_join_ssid);
    } else if (rc == HAL_WIFI_E_NOT_FOUND) {
        snprintf(msg, sizeof(msg), "%s is out of range.", s_join_ssid);
    } else if (rc == HAL_WIFI_E_NO_RADIO) {
        snprintf(msg, sizeof(msg), "The Wi-Fi radio did not start.");
    } else {
        snprintf(msg, sizeof(msg), "Could not connect to %s.", s_join_ssid);
    }
    refresh();
    ui_alert(UI_ALERT_ERROR, "Wi-Fi", msg, "OK");
}

static void time_done(int rc)
{
    if (rc != HAL_WIFI_OK) {
        refresh();
        ui_alert(UI_ALERT_ERROR, "Set Clock", "The time server did not answer. Try again later.",
                 "OK");
        return;
    }
    int64_t utc = hal_wifi_time();
    hal_rtc_set(utc);
    alarm_rearm_all(); /* every next occurrence depends on the time */
    dt_t t;
    dt_from_secs(tz_local(utc), &t);
    char hm[16];
    dt_format_time(t.hour, t.min, hm, sizeof(hm));
    show_state();
    snprintf(s_detail, sizeof(s_detail), "Clock set to %s", hm);
    sync_widgets();
    ui_form_draw(&s_form);
}

/* ---- Remembered networks ------------------------------------------------------------- */

enum { ID_R_TEXT = 1, ID_R_LIST, ID_R_DONE, ID_R_FORGET };

static char s_saved_names[NET_SAVED_MAX][HAL_WIFI_SSID_MAX + 1];
static const char *s_saved_items[NET_SAVED_MAX];
static ui_list_t s_saved_list = {.items = s_saved_items, .sel = -1};
static ui_widget_t s_r_w[] = {
    {ID_R_TEXT, UI_LABEL, 0, {6, 20, 228, 14}, "Joined by itself when in range:", NULL, 0, NULL,
     UI_A_WIDE},
    {ID_R_LIST, UI_LIST, 0, {6, 38, 228, 170}, NULL, NULL, 0, &s_saved_list,
     UI_A_WIDE | UI_A_TALL},
    {ID_R_DONE, UI_BUTTON, 0, {6, 216, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_R_FORGET, UI_BUTTON, 0, {52, 216, 60, 16}, "Forget...", NULL, 0, NULL, UI_A_BOTTOM},
};
static void saved_note(ui_form_t *f);
static ui_form_t s_r_form = {
    .title = "Remembered Networks", .widgets = s_r_w, .count = 4, .draw = saved_note};

static void saved_note(ui_form_t *f)
{
    (void)f;
    if (s_saved_list.count == 0) {
        ui_text_draw(&ui_font_std, 12, 44, "No networks are remembered.",
                     ui_role(UI_ROLE_TEXT));
    }
}

/* The list from os/net.c: names only (the passwords stay in the file). */
static void saved_load(void)
{
    size_t mark = os_app_heap_mark();
    net_saved_t *list = os_app_alloc(NET_SAVED_MAX * sizeof(*list));
    int n = list ? net_saved_list(list, NET_SAVED_MAX) : 0;
    for (int i = 0; i < n; i++) {
        snprintf(s_saved_names[i], sizeof(s_saved_names[i]), "%s", list[i].ssid);
        s_saved_items[i] = s_saved_names[i];
    }
    if (list) {
        memset(list, 0, NET_SAVED_MAX * sizeof(*list));
    }
    os_app_heap_release(mark);
    s_saved_list.count = (int16_t)n;
    s_saved_list.top = 0;
    if (s_saved_list.sel >= n) {
        s_saved_list.sel = (int16_t)(n - 1);
    }
    s_r_w[3].flags = s_saved_list.sel >= 0 ? 0 : UI_F_DISABLED;
}

static void saved_dialog(void)
{
    s_saved_list.sel = -1;
    saved_load();
    s_r_form.track = -1;
    ui_form_draw(&s_r_form);
    evt_t e;
    bool done = false;
    while (!done && ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&s_r_form);
        } else if (ui_form_handle(&s_r_form, &e)) {
            /* tapped */
        } else if (e.type == EVT_LST_SELECT) {
            s_r_w[3].flags = 0;
            ui_form_draw_widget(&s_r_form, ID_R_FORGET);
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == ID_R_DONE) {
            done = true;
        } else if (e.type == EVT_CTL_SELECT && e.ctl.id == ID_R_FORGET &&
                   s_saved_list.sel >= 0) {
            char msg[96];
            const char *name = s_saved_names[s_saved_list.sel];
            snprintf(msg, sizeof(msg), "Forget %s and its password?", name);
            if (ui_alert(UI_ALERT_CONFIRM, "Forget Network", msg, "Forget|Cancel") == 0) {
                net_forget(name);
                saved_load();
            }
            ui_form_draw(&s_r_form);
        }
        /* EVT_WIFI meanwhile: the main screen is redrawn when the dialog closes. */
    }
    int st = hal_wifi_state();
    if (st == HAL_WIFI_READY || st == HAL_WIFI_CONNECTED) {
        scan_done(); /* the selection again: a forgotten network is no longer picked */
    }
    refresh();
}

/* ---- App ------------------------------------------------------------------------------- */

static void wifi_start(void)
{
    s_count = 0;
    s_list.count = 0;
    s_list.sel = -1;
    s_manual = false;
    s_form.track = -1;
    int st = hal_wifi_state();
    if (st == HAL_WIFI_READY || st == HAL_WIFI_CONNECTED) {
        scan_done();     /* what the last scan saw, at once */
        hal_wifi_scan(); /* and a fresh look */
    }
    refresh();
}

static void wifi_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        refresh();
        return;
    }
    if (e->type == EVT_WIFI) {
        switch (e->ctl.id) {
        case HAL_WIFI_EV_SCAN:
            scan_done();
            break;
        case HAL_WIFI_EV_CONNECT:
            connect_done(e->ctl.value);
            break;
        case HAL_WIFI_EV_TIME:
            time_done(e->ctl.value);
            return;
        default:
            break;
        }
        refresh();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_LST_SELECT) {
        sync_widgets();
        ui_form_draw_widget(&s_form, ID_CONNECT);
    } else if (e->type == EVT_CTL_SELECT) {
        switch (e->ctl.id) {
        case ID_ON:
            net_set_enabled(true);
            refresh();
            break;
        case ID_OFF:
            net_set_enabled(false);
            refresh();
            break;
        case ID_DONE:
            os_switch_app(&settings_app);
            break;
        case ID_SCAN:
            hal_wifi_scan();
            break;
        case ID_CONNECT:
            if (hal_wifi_state() == HAL_WIFI_CONNECTED) {
                net_disconnect();
            } else {
                connect_selected();
            }
            break;
        case ID_CLOCK:
            hal_wifi_get_time();
            snprintf(s_detail, sizeof(s_detail), "Asking a time server...");
            ui_form_draw_widget(&s_form, ID_DETAIL);
            break;
        default:
            break;
        }
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_SAVED) {
        saved_dialog();
    }
}

/* No stop(): leaving this screen leaves Wi-Fi as the user set it. */
const os_app_t wifi_app = {
    .name = "wifi",
    .title = "Wi-Fi",
    .start = wifi_start,
    .handle = wifi_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
