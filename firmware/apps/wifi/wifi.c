/*
 * wifi — the Wi-Fi screen, opened from Settings.
 *
 * The radio is on only while this screen is open (CLAUDE.md §3): start() powers it and
 * scans, stop() turns it off. Picking a network and Connect joins it (asking for the
 * password of a secured one); a network joined once is remembered ("wifi.ssid" /
 * "wifi.pass" in the OS settings on internal flash, never on the card) and joined by
 * itself next time it is in range. Set Clock asks an internet time server and sets the
 * RTC.
 */
#include "apps/wifi/wifi.h"

#include <stdio.h>
#include <string.h>

#include "apps/settings/settings.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

enum {
    ID_STATUS_L = 1,
    ID_STATUS,
    ID_DETAIL,
    ID_NETS_L,
    ID_LIST,
    ID_DONE,
    ID_SCAN,
    ID_CONNECT,
    ID_CLOCK
};
enum { CMD_FORGET = 1 };

static hal_wifi_net_t s_nets[HAL_WIFI_SCAN_MAX];
static const char *s_items[HAL_WIFI_SCAN_MAX];
static int s_count;
static char s_status[48], s_detail[48];
static char s_join_ssid[HAL_WIFI_SSID_MAX + 1], s_join_pass[HAL_WIFI_PASS_MAX + 1];
static char s_ssid[HAL_WIFI_SSID_MAX + 1]; /* connected to */
static bool s_auto_tried;

static void draw_net(int index, ui_rect_t r, bool selected);
static ui_list_t s_list = {.items = s_items, .sel = -1, .draw_item = draw_net};

static ui_widget_t s_w[] = {
    {ID_STATUS_L, UI_LABEL, 0, {6, 22, 50, 14}, "Status:", &ui_font_bold, 0, NULL},
    {ID_STATUS, UI_LABEL, 0, {58, 22, 178, 14}, s_status, NULL, 0, NULL},
    {ID_DETAIL, UI_LABEL, 0, {58, 36, 178, 11}, s_detail, &ui_font_small, 0, NULL},
    {ID_NETS_L, UI_LABEL, 0, {6, 52, 100, 14}, "Networks:", &ui_font_bold, 0, NULL},
    {ID_LIST, UI_LIST, 0, {6, 68, 228, 140}, NULL, NULL, 0, &s_list},
    {ID_DONE, UI_BUTTON, 0, {6, 216, 40, 16}, "Done", NULL, 0, NULL},
    {ID_SCAN, UI_BUTTON, 0, {52, 216, 40, 16}, "Scan", NULL, 0, NULL},
    {ID_CONNECT, UI_BUTTON, 0, {98, 216, 74, 16}, "Connect", NULL, 0, NULL},
    {ID_CLOCK, UI_BUTTON, 0, {178, 216, 56, 16}, "Set Clock", NULL, 0, NULL},
};

static const ui_menu_item_t s_wifi_items[] = {{CMD_FORGET, "Forget Network", 'F'}};
static const ui_menu_t s_menus[] = {{"Wi-Fi", s_wifi_items, 1}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static ui_form_t s_form = {.title = "Wi-Fi",
                           .widgets = s_w,
                           .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
                           .menu = &s_menubar};

/* ---- Drawing --------------------------------------------------------------------------- */

/* Name on the left; padlock and signal bars on the right. */
static void draw_net(int index, ui_rect_t r, bool selected)
{
    const hal_wifi_net_t *n = &s_nets[index];
    ui_color_t fg = ui_role(selected ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    bool here = s_ssid[0] && !strcmp(n->ssid, s_ssid);
    int x = r.x + 2;
    if (here) {
        ui_draw_check(x, r.y + r.h / 2 - 3, fg); /* the network we are on */
    }
    ui_text_draw_trunc(&ui_font_std, x + 10, ty, n->ssid, r.w - 46, fg);
    /* Signal: 4 bars, -50 dBm or better = all. */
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

static void set_status(const char *status, const char *detail)
{
    snprintf(s_status, sizeof(s_status), "%s", status);
    snprintf(s_detail, sizeof(s_detail), "%s", detail ? detail : "");
}

static void show_state(int state)
{
    char a[40], d[48];
    switch (state) {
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
        snprintf(d, sizeof(d), "Joining %s...", s_join_ssid);
        set_status(d, NULL);
        break;
    case HAL_WIFI_CONNECTED:
        snprintf(d, sizeof(d), "Connected to %s", s_ssid);
        if (hal_wifi_address(a, sizeof(a))) {
            char addr[48];
            snprintf(addr, sizeof(addr), "Address %s", a);
            set_status(d, addr);
        } else {
            set_status(d, NULL);
        }
        break;
    default:
        set_status("Not connected", NULL);
        break;
    }
}

static void sync_buttons(void)
{
    int st = hal_wifi_state();
    bool connected = st == HAL_WIFI_CONNECTED;
    bool idle = st == HAL_WIFI_READY || connected;
    s_w[6].flags = idle ? 0 : UI_F_DISABLED; /* Scan */
    s_w[7].text = connected ? "Disconnect" : "Connect";
    s_w[7].flags = idle && (connected || s_list.sel >= 0) ? 0 : UI_F_DISABLED;
    s_w[8].flags = connected ? 0 : UI_F_DISABLED; /* Set Clock */
}

static void refresh(void)
{
    show_state(hal_wifi_state());
    sync_buttons();
    ui_form_draw(&s_form);
}

/* ---- Password dialog ------------------------------------------------------------------- */

enum { ID_P_TEXT = 1, ID_P_LABEL, ID_P_FIELD, ID_P_OK, ID_P_CANCEL };

static char s_pw_prompt[64];
static char s_pw_buf[HAL_WIFI_PASS_MAX + 1];
static ui_field_t s_pw_field = {.buf = s_pw_buf, .cap = sizeof(s_pw_buf), .editable = true};
static ui_widget_t s_pw_w[] = {
    {ID_P_TEXT, UI_LABEL, 0, {6, 28, 228, 14}, s_pw_prompt, NULL, 0, NULL},
    {ID_P_LABEL, UI_LABEL, 0, {6, 50, 76, 14}, "Password:", &ui_font_bold, 0, NULL},
    {ID_P_FIELD, UI_FIELD, 0, {84, 50, 150, 14}, NULL, NULL, 0, &s_pw_field},
    {ID_P_OK, UI_BUTTON, 0, {6, 216, 60, 16}, "Connect", NULL, 0, NULL},
    {ID_P_CANCEL, UI_BUTTON, 0, {72, 216, 56, 16}, "Cancel", NULL, 0, NULL},
};
static ui_form_t s_pw_form = {.title = "Wi-Fi Password", .widgets = s_pw_w, .count = 5};

/* Asks for `ssid`'s password into s_join_pass. False if cancelled. */
static bool ask_password(const char *ssid, const char *initial)
{
    snprintf(s_pw_prompt, sizeof(s_pw_prompt), "Network: %s", ssid);
    ui_field_set_text(&s_pw_form, ID_P_FIELD, initial);
    s_pw_form.focus = ID_P_FIELD;
    s_pw_form.track = -1;
    bool saved = ui_fb_save_rows(0, UI_APP_AREA_H);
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
    return ok;
}

/* ---- Actions --------------------------------------------------------------------------- */

static void join(const char *ssid, const char *pass)
{
    if (ssid != s_join_ssid) {
        snprintf(s_join_ssid, sizeof(s_join_ssid), "%s", ssid);
    }
    if (pass != s_join_pass) {
        snprintf(s_join_pass, sizeof(s_join_pass), "%s", pass);
    }
    hal_wifi_connect(s_join_ssid, s_join_pass);
}

static void connect_selected(void)
{
    if (s_list.sel < 0 || s_list.sel >= s_count) {
        return;
    }
    const hal_wifi_net_t *n = &s_nets[s_list.sel];
    const char *saved_ssid = cfg_get_str("wifi.ssid", "");
    const char *saved_pass = !strcmp(saved_ssid, n->ssid) ? cfg_get_str("wifi.pass", "") : "";
    if (n->secure) {
        if (!ask_password(n->ssid, saved_pass)) {
            refresh();
            return;
        }
        join(n->ssid, s_join_pass);
    } else {
        join(n->ssid, "");
    }
    refresh();
}

static void scan_done(void)
{
    s_count = hal_wifi_networks(s_nets, HAL_WIFI_SCAN_MAX);
    const char *saved = cfg_get_str("wifi.ssid", "");
    int sel = -1;
    for (int i = 0; i < s_count; i++) {
        s_items[i] = s_nets[i].ssid;
        if (!strcmp(s_nets[i].ssid, s_ssid[0] ? s_ssid : saved)) {
            sel = i;
        }
    }
    s_list.count = (int16_t)s_count;
    s_list.top = 0;
    s_list.sel = (int16_t)sel;
    if (s_count == 0) {
        set_status("No networks found", "Move closer, or tap Scan to look again.");
    }
    /* Join the remembered network by itself, once per visit. */
    if (!s_auto_tried && sel >= 0 && saved[0] && hal_wifi_state() == HAL_WIFI_READY) {
        s_auto_tried = true;
        join(saved, cfg_get_str("wifi.pass", ""));
    }
}

static void connect_done(int rc)
{
    if (rc == HAL_WIFI_OK) {
        snprintf(s_ssid, sizeof(s_ssid), "%s", s_join_ssid);
        cfg_set_str("wifi.ssid", s_join_ssid);
        cfg_set_str("wifi.pass", s_join_pass);
        return;
    }
    s_ssid[0] = '\0';
    char msg[96];
    if (rc == HAL_WIFI_E_AUTH) {
        snprintf(msg, sizeof(msg), "The password for %s is not right.", s_join_ssid);
    } else if (rc == HAL_WIFI_E_NOT_FOUND) {
        snprintf(msg, sizeof(msg), "%s is out of range.", s_join_ssid);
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
    char hm[16], d[48];
    dt_format_time(t.hour, t.min, hm, sizeof(hm));
    snprintf(d, sizeof(d), "Clock set to %s", hm);
    show_state(hal_wifi_state());
    snprintf(s_detail, sizeof(s_detail), "%s", d);
    sync_buttons();
    ui_form_draw(&s_form);
}

static void forget(void)
{
    const char *saved = cfg_get_str("wifi.ssid", "");
    if (!saved[0]) {
        ui_alert(UI_ALERT_INFO, "Forget Network", "No network is remembered.", "OK");
        return;
    }
    char msg[80];
    snprintf(msg, sizeof(msg), "Forget %s and its password?", saved);
    if (ui_alert(UI_ALERT_CONFIRM, "Forget Network", msg, "Forget|Cancel") == 0) {
        cfg_set_str("wifi.ssid", "");
        cfg_set_str("wifi.pass", "");
        if (hal_wifi_state() == HAL_WIFI_CONNECTED) {
            hal_wifi_disconnect();
        }
    }
    refresh();
}

/* ---- App ------------------------------------------------------------------------------- */

static void wifi_start(void)
{
    s_count = 0;
    s_list.count = 0;
    s_list.sel = -1;
    s_ssid[0] = '\0';
    s_auto_tried = false;
    s_form.track = -1;
    set_status("Starting...", NULL);
    hal_wifi_on();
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
        case HAL_WIFI_EV_STATE:
            if (e->ctl.value == HAL_WIFI_READY && s_count == 0 && !s_auto_tried) {
                hal_wifi_scan(); /* first time up */
            }
            if (e->ctl.value != HAL_WIFI_CONNECTED && e->ctl.value != HAL_WIFI_SCANNING) {
                s_ssid[0] = '\0';
            }
            break;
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
        if (e->ctl.id == HAL_WIFI_EV_SCAN && s_count == 0) {
            set_status("No networks found", "Move closer, or tap Scan to look again.");
            ui_form_draw(&s_form);
        }
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_LST_SELECT) {
        sync_buttons();
        ui_form_draw_widget(&s_form, ID_CONNECT);
    } else if (e->type == EVT_CTL_SELECT) {
        switch (e->ctl.id) {
        case ID_DONE:
            os_switch_app(&settings_app);
            break;
        case ID_SCAN:
            hal_wifi_scan();
            break;
        case ID_CONNECT:
            if (hal_wifi_state() == HAL_WIFI_CONNECTED) {
                hal_wifi_disconnect();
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
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_FORGET) {
        forget();
    }
}

static void wifi_stop(void)
{
    hal_wifi_off(); /* the radio is never left on behind the user's back */
}

const os_app_t wifi_app = {
    .name = "wifi",
    .title = "Wi-Fi",
    .start = wifi_start,
    .handle = wifi_handle,
    .stop = wifi_stop,
    .flags = OS_APP_HIDDEN,
};
