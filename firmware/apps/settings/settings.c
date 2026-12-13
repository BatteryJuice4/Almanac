/*
 * settings — system preferences: the display theme (mono or color), which switches live
 * and is saved as "display.color", the time zone ("clock.tz", see os/tz.h), and the way
 * to the Wi-Fi and Bluetooth screens, Wake on NFC tap ("nfc.wake", off by default; the OS
 * arms it when turning off), auto-off ("power.auto_off", seconds; os.h) and where power
 * comes from (battery, USB, a wireless pad). Apps... lists the apps with a settings page
 * (built-in apps' os_app_t.settings, card apps' manifest "settings": os/appset.h);
 * Language... opens the user's languages (apps/language, docs/unicode.md).
 */
#include "apps/settings/settings.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/bluetooth/bluetooth.h"
#include "apps/digitizer/digitizer.h"
#include "apps/apps.h"
#include "apps/language/language.h"
#include "apps/words/words.h"
#include "apps/parts/parts.h"
#include "apps/backup/backup_app.h"
#include "apps/sounds/sounds_app.h"
#include "apps/wifi/wifi.h"
#include "apps/notify/notify_app.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/battery.h"
#include "os/cfg.h"
#include "os/appset.h"
#include "os/bt.h"
#include "os/pkg.h"
#include "os/tz.h"
#include "ui/form.h"
#include "pda.h"

enum {
    ID_DISPLAY = 1,
    ID_MONO,
    ID_COLOR,
    ID_LARGE,
    ID_TZ_L,
    ID_TZ,
    ID_TZ_HINT,
    ID_WIFI_L,
    ID_WIFI,
    ID_WIFI_HINT,
    ID_BT_L,
    ID_BT,
    ID_BT_HINT,
    ID_NFC_L,
    ID_NFC,
    ID_NFC_HINT,
    ID_OFF_L,
    ID_OFF,
    ID_POWER_HINT,
    ID_APPS_L,
    ID_APPS,
    ID_LANG
};

static const char *s_tz_items[80];
static ui_list_t s_tz_list = {s_tz_items, 0, 0, 0, NULL};
static char s_tz_hint[48];
static char s_wifi_hint[48];
static char s_bt_hint[48];
static char s_nfc_hint[48];
static char s_power_hint[48];
static const int s_off_secs[] = {60, 120, 180};
static const char *s_off_items[] = {"1 minute", "2 minutes", "3 minutes"};
static ui_list_t s_off_list = {s_off_items, 3, 1, 0, NULL};

static ui_widget_t s_w[] = {
    {ID_DISPLAY, UI_LABEL, UI_F_RIGHT, {4, 22, 70, 18}, "Display:", &ui_font_bold, 0, NULL},
    {ID_MONO, UI_PUSH, 0, {80, 22, 56, 18}, "Mono", NULL, 1, NULL},
    {ID_COLOR, UI_PUSH, 0, {135, 22, 56, 18}, "Color", NULL, 1, NULL},
    {ID_LARGE, UI_CHECK, 0, {80, 41, 110, 15}, "Large text", NULL, 0, NULL},
    {ID_TZ_L, UI_LABEL, UI_F_RIGHT, {4, 58, 70, 16}, "Time zone:", &ui_font_bold, 0, NULL},
    {ID_TZ, UI_POPUP, 0, {80, 58, 150, 16}, "", NULL, 0, &s_tz_list, UI_A_WIDE},
    {ID_TZ_HINT, UI_LABEL, 0, {80, 75, 156, 11}, s_tz_hint, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_WIFI_L, UI_LABEL, UI_F_RIGHT, {4, 91, 70, 16}, "Wi-Fi:", &ui_font_bold, 0, NULL},
    {ID_WIFI, UI_BUTTON, 0, {80, 91, 70, 16}, "Wi-Fi...", NULL, 0, NULL},
    {ID_WIFI_HINT, UI_LABEL, 0, {80, 108, 156, 11}, s_wifi_hint, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_BT_L, UI_LABEL, UI_F_RIGHT, {4, 124, 70, 16}, "Bluetooth:", &ui_font_bold, 0, NULL},
    {ID_BT, UI_BUTTON, 0, {80, 124, 84, 16}, "Bluetooth...", NULL, 0, NULL},
    {ID_BT_HINT, UI_LABEL, 0, {80, 141, 156, 11}, s_bt_hint, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_NFC_L, UI_LABEL, UI_F_RIGHT, {4, 157, 70, 16}, "NFC:", &ui_font_bold, 0, NULL},
    {ID_NFC, UI_CHECK, 0, {80, 157, 110, 16}, "Wake on tap", NULL, 0, NULL},
    {ID_NFC_HINT, UI_LABEL, 0, {80, 174, 156, 11}, s_nfc_hint, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_OFF_L, UI_LABEL, UI_F_RIGHT, {4, 190, 70, 16}, "Auto-off:", &ui_font_bold, 0, NULL},
    {ID_OFF, UI_POPUP, 0, {80, 190, 110, 16}, "", NULL, 0, &s_off_list},
    {ID_POWER_HINT, UI_LABEL, 0, {80, 207, 156, 11}, s_power_hint, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_APPS_L, UI_LABEL, UI_F_RIGHT, {4, 222, 70, 16}, "More:", &ui_font_bold, 0, NULL,
     UI_A_BOTTOM},
    {ID_APPS, UI_BUTTON, 0, {80, 222, 60, 16}, "Apps...", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_LANG, UI_BUTTON, 0, {146, 222, 84, 16}, "Language...", NULL, 0, NULL, UI_A_BOTTOM},
};

enum { CMD_DIGITIZER = 1, CMD_NOTIFY, CMD_APPS, CMD_LANG, CMD_WORDS, CMD_PARTS, CMD_SOUNDS, CMD_BACKUP, CMD_ABOUT };
static const ui_menu_item_t s_opt_items[] = {
    {CMD_DIGITIZER, "Digitizer", 'D'},  {CMD_NOTIFY, "Notifications...", 0},
    {CMD_APPS, "App Settings...", 'A'}, {CMD_LANG, "Language...", 'L'},
    {CMD_WORDS, "Words...", 'W'},       {CMD_PARTS, "Parts...", 'P'},
    {CMD_SOUNDS, "Sounds...", 'S'},     {CMD_BACKUP, "Backup...", 'B'},
    {0, NULL, 0},                       {CMD_ABOUT, "About Almanac", 0}};
static const ui_menu_t s_menus[] = {{"Options", s_opt_items, 10}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static ui_form_t s_form = {
    .title = "Settings",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
    .menu = &s_menubar,
};

static void sync_buttons(void)
{
    bool color = ui_theme_is_color();
    bool can = hal_lcd_info()->color; /* a black-and-white panel: no choice to offer */
    s_w[1].flags = (uint8_t)((color ? 0 : UI_F_ON) | (can ? 0 : UI_F_HIDDEN));
    s_w[2].flags = (uint8_t)((color ? UI_F_ON : 0) | (can ? 0 : UI_F_HIDDEN));
    /* Large text under Mono and Color, or in their place on a black-and-white panel. */
    s_w[3].r.y = (int16_t)(can ? 41 : 23);
    s_w[3].flags = ui_text_large() ? UI_F_ON : 0;
}

static void sync_tz(void)
{
    int i = tz_device_index();
    const tz_rule_t *r = tz_device();
    int now = tz_offset(r, hal_rtc_get());
    char off[16];
    tz_format_offset(now, off, sizeof(off));
    if (!tz_device_chosen()) {
        snprintf(s_tz_hint, sizeof(s_tz_hint), "Not set: times are kept as UTC.");
    } else if (r->has_dst) {
        snprintf(s_tz_hint, sizeof(s_tz_hint), "%s now (%s time).", off,
                 now == r->dst ? "daylight" : "standard");
    } else {
        snprintf(s_tz_hint, sizeof(s_tz_hint), "%s, no daylight saving.", off);
    }
    s_tz_list.sel = (int16_t)i;
    s_w[5].text = tz_zones[i].name; /* a popup choice points the trigger at its item */
}

static void sync_wifi(void)
{
    char ssid[HAL_WIFI_SSID_MAX + 1];
    int st = hal_wifi_state();
    if (st == HAL_WIFI_OFF) {
        snprintf(s_wifi_hint, sizeof(s_wifi_hint), "Off.");
    } else if (st == HAL_WIFI_CONNECTED && hal_wifi_ssid(ssid, sizeof(ssid))) {
        snprintf(s_wifi_hint, sizeof(s_wifi_hint), "On, connected to %.24s.", ssid);
    } else {
        snprintf(s_wifi_hint, sizeof(s_wifi_hint), "On, not connected.");
    }
}

static void sync_bt(void)
{
    if (hal_bt_state() == HAL_BT_OFF) {
        snprintf(s_bt_hint, sizeof(s_bt_hint), "Off.");
    } else {
        snprintf(s_bt_hint, sizeof(s_bt_hint), "On, as \"%.24s\".", bt_name());
    }
}

static void sync_nfc(void)
{
    ui_widget_t *w = ui_form_get(&s_form, ID_NFC);
    bool on = cfg_get_bool("nfc.wake", false);
    if (!hal_nfc_present()) {
        w->flags = UI_F_HIDDEN;
        snprintf(s_nfc_hint, sizeof(s_nfc_hint), "This device has no NFC.");
        return;
    }
    w->flags = on ? UI_F_ON : 0;
    snprintf(s_nfc_hint, sizeof(s_nfc_hint), "%s",
             on ? "A tag at the back turns it on." : "Off: tags do not turn it on.");
}

static void sync_power(void)
{
    unsigned p = hal_power_source();
    const char *from = p & HAL_PWR_WIRELESS ? "on the wireless pad" : "from USB";
    int pct = battery_percent();
    char level[16] = "";
    if (pct >= 0) {
        snprintf(level, sizeof(level), ", %d%%", pct);
    }
    if (!(p & (HAL_PWR_USB | HAL_PWR_WIRELESS))) {
        snprintf(s_power_hint, sizeof(s_power_hint), "On battery%s.", level);
    } else if (p & HAL_PWR_FULL) {
        snprintf(s_power_hint, sizeof(s_power_hint), "Charged, %s.", from);
    } else if (p & HAL_PWR_FAULT) { /* too hot or cold, input too high... */
        snprintf(s_power_hint, sizeof(s_power_hint), "Not charging: charger fault.");
    } else if (p & HAL_PWR_CHARGING) { /* short, to leave room for the level */
        snprintf(s_power_hint, sizeof(s_power_hint), "Charging %s%s.",
                 p & HAL_PWR_WIRELESS ? "on the pad" : "from USB", level);
    } else {
        snprintf(s_power_hint, sizeof(s_power_hint), "Powered %s.", from);
    }
}

static void sync_off(void)
{
    int secs = (int)cfg_get_int("power.auto_off", OS_AUTO_OFF_DEFAULT);
    int i = secs <= 60 ? 0 : secs <= 120 ? 1 : 2;
    s_off_list.sel = (int16_t)i;
    ui_form_get(&s_form, ID_OFF)->text = s_off_items[i];
}

/* ---- Settings > Apps ------------------------------------------------------------------ */

#define APPS_MAX 64

typedef struct {
    const os_app_t *app; /* built in, with app->settings */
    const pkg_t *pkg;    /* or a card app with a page in its manifest */
} app_page_t;

static int collect(app_page_t *out, const char **titles)
{
    int n = 0;
    for (int i = 0; i < apps_builtin_count && n < APPS_MAX; i++) {
        const os_app_t *a = apps_builtin[i];
        if (a->settings && !(a->flags & OS_APP_HIDDEN)) {
            out[n++] = (app_page_t){a, NULL};
        }
    }
    pkg_refresh();
    for (int i = 0; i < pkg_count() && n < APPS_MAX; i++) {
        const pkg_t *p = pkg_get(i);
        if (p->info.has_settings) {
            out[n++] = (app_page_t){&p->app, p};
        }
    }
    /* A-Z, as people look for a name */
    for (int i = 1; i < n; i++) {
        for (int k = i; k > 0 && strcmp(out[k - 1].app->title, out[k].app->title) > 0; k--) {
            app_page_t t = out[k];
            out[k] = out[k - 1];
            out[k - 1] = t;
        }
    }
    for (int i = 0; i < n; i++) {
        titles[i] = out[i].app->title;
    }
    return n;
}

static void open_page(const app_page_t *p)
{
    if (p->pkg) {
        appset_dialog(p->pkg->info.id, p->app->title);
    } else {
        p->app->settings();
    }
}

void settings_apps_dialog(void)
{
    enum { A_LIST = 1, A_EMPTY, A_DONE };
    static app_page_t pages[APPS_MAX];
    static const char *titles[APPS_MAX];
    static ui_list_t list = {titles, 0, -1, 0, NULL};
    static ui_widget_t w[] = {
        {A_LIST, UI_LIST, 0, {4, 20, 232, 196}, NULL, NULL, 0, &list, UI_A_FILL},
        {A_EMPTY, UI_LABEL, UI_F_CENTER, {4, 100, 232, 15}, "No apps have settings.", NULL, 0,
         NULL, UI_A_WIDE},
        {A_DONE, UI_BUTTON, 0, {4, 222, 50, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    };
    ui_form_t f = {.title = "App Settings", .widgets = w, .count = 3};
    list.count = (int16_t)collect(pages, titles);
    list.sel = -1;
    list.top = 0;
    w[0].flags = list.count ? 0 : UI_F_HIDDEN;
    w[1].flags = (uint8_t)(UI_F_CENTER | (list.count ? UI_F_HIDDEN : 0));
    f.track = -1;
    ui_form_draw(&f);
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
            continue;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_LST_SELECT && e.ctl.id == A_LIST && e.ctl.value >= 0 &&
            e.ctl.value < list.count) {
            open_page(&pages[e.ctl.value]);
            list.sel = -1;
            ui_form_draw(&f);
        } else if ((e.type == EVT_CTL_SELECT && e.ctl.id == A_DONE) ||
                   (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        }
    }
    ui_form_closed(&f);
    evt_post_simple(EVT_REDRAW);
}

static void settings_start(void)
{
    if (s_tz_list.count == 0) {
        for (int i = 0; i < tz_zone_count && i < (int)(sizeof(s_tz_items) / sizeof(s_tz_items[0]));
             i++) {
            s_tz_items[i] = tz_zones[i].name;
            s_tz_list.count++;
        }
    }
    sync_buttons();
    sync_tz();
    sync_wifi();
    sync_bt();
    sync_nfc();
    sync_off();
    sync_power();
    ui_form_draw(&s_form);
}

static void settings_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        sync_buttons();
    }
    if (e->type == EVT_BT) {
        sync_bt();
        ui_form_draw_widget(&s_form, ID_BT_HINT);
        return;
    }
    if (e->type == EVT_POWER) { /* plugged in, put on the pad, charged... */
        sync_power();
        ui_form_draw_widget(&s_form, ID_POWER_HINT);
        return;
    }
    if (e->type == EVT_WIFI) { /* joined, lost, switched off... */
        sync_wifi();
        ui_form_draw_widget(&s_form, ID_WIFI_HINT);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT && (e->ctl.id == ID_MONO || e->ctl.id == ID_COLOR)) {
        bool color = e->ctl.id == ID_COLOR;
        ui_theme_set_color(color); /* posts EVT_REDRAW */
        cfg_set_bool("display.color", color);
        cfg_save();
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_TZ) {
        tz_set_device(e->ctl.value);
        alarm_rearm_all(); /* every alarm's UTC time moves */
        sync_tz();
        ui_form_draw_widget(&s_form, ID_TZ);
        ui_form_draw_widget(&s_form, ID_TZ_HINT);
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_OFF && e->ctl.value >= 0 &&
               e->ctl.value < 3) {
        cfg_set_int("power.auto_off", s_off_secs[e->ctl.value]); /* saved when Settings stops */
        sync_off();
        ui_form_draw_widget(&s_form, ID_OFF);
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_LARGE) {
        ui_text_set_large(e->ctl.value != 0); /* posts EVT_REDRAW */
        cfg_set_bool("display.large_text", e->ctl.value != 0);
        cfg_save();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_NFC) {
        cfg_set_bool("nfc.wake", e->ctl.value != 0); /* saved when Settings stops */
        sync_nfc();
        ui_form_draw_widget(&s_form, ID_NFC_HINT);
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_WIFI) {
        os_switch_app(&wifi_app);
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_BT) {
        os_switch_app(&bluetooth_app);
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_DIGITIZER) {
        os_switch_app(&digitizer_app); /* recalibrate the touch screen */
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_NOTIFY) {
        notify_app_open_settings(); /* whether opening an app clears its notifications */
    } else if ((e->type == EVT_MENU && e->ctl.id == CMD_APPS) ||
               (e->type == EVT_CTL_SELECT && e->ctl.id == ID_APPS)) {
        settings_apps_dialog();
    } else if ((e->type == EVT_MENU && e->ctl.id == CMD_LANG) ||
               (e->type == EVT_CTL_SELECT && e->ctl.id == ID_LANG)) {
        os_switch_app(&language_app);
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_WORDS) {
        os_switch_app(&words_app);
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_SOUNDS) {
        os_switch_app(&sounds_app); /* alarms and messages: sound, vibration, quiet hours */
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_BACKUP) {
        os_switch_app(&backup_app); /* nightly copies on the card */
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_PARTS) {
        os_switch_app(&parts_app); /* what is built in, what a module brings */
    } else if (e->type == EVT_MENU && e->ctl.id == CMD_ABOUT) {
        ui_alert(UI_ALERT_INFO, "About Almanac", "Almanac - Phase 8 preview", "OK");
    }
}

const os_app_t settings_app = {
    .name = "settings",
    .title = "Settings",
    .start = settings_start,
    .handle = settings_handle,
    .draw_icon = icon_settings,
    .categories = PDA_CAT_SYSTEM,
};
