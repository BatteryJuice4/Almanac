/*
 * set_power — Settings > Power: the battery now and over the last two weeks (the power
 * history, os/powerlog.h), about how long it will last, Auto-off, the battery's look in the
 * launcher's title row, what may wake the device while it is off, and Battery Use... (what
 * used it: set_battuse.c).
 */
#include <stdio.h>
#include <string.h>

#include "apps/launcher/launcher.h"
#include "apps/settings/set_pages.h"
#include "apps/settings/settings.h"
#include "hal.h"
#include "os/backup.h"
#include "os/battery.h"
#include "os/air.h"
#include "os/cell.h"
#include "os/cfg.h"
#include "os/mail_acct.h"
#include "os/part.h"
#include "os/powerlog.h"
#include "os/wxwatch.h"
#include "pda.h"
#include "os/tr.h"
#include "ui/form.h"

#define POINTS   57
#define SPAN_MAX (14 * 86400)

enum {
    ID_BAT = 1, ID_CHART, ID_FROM, ID_TO, ID_LEFT, ID_NONE, ID_OFF_L, ID_OFF, ID_BATT_L, ID_BATT, ID_BG_L, ID_MAIL,
    ID_WX, ID_BACKUP, ID_NFC, ID_CELL, ID_DONE, ID_USE
};

static char s_bat[48], s_left[48], s_from[24];
static int16_t s_v[POINTS];
static ui_chart_t s_chart = {s_v, 0, 0, 100};
static const int s_secs[] = {60, 120, 180};
static const char *const s_off_items[] = {"1 minute", "2 minutes", "3 minutes"};
static ui_list_t s_off_list = {s_off_items, 3, 1, 0, NULL};
static const char *const s_batt_items[] = {"Icon and %", "Icon", "Percentage", "Hidden"};
static ui_list_t s_batt_list = {s_batt_items, 4, 0, 0, NULL};

static ui_widget_t s_w[] = {
    {ID_BAT, UI_LABEL, 0, {6, 20, 228, 14}, s_bat, &ui_font_bold, 0, NULL, UI_A_WIDE},
    {ID_CHART, UI_CHART, 0, {6, 36, 228, 40}, NULL, NULL, 0, &s_chart, UI_A_WIDE,
     UI_S_CHART_LINE},
    {ID_FROM, UI_LABEL, 0, {6, 77, 80, 11}, s_from, &ui_font_small, 0, NULL},
    {ID_TO, UI_LABEL, UI_F_RIGHT, {184, 77, 50, 11}, "now", &ui_font_small, 0, NULL, UI_A_RIGHT},
    {ID_LEFT, UI_LABEL, UI_F_RIGHT, {124, 20, 110, 14}, s_left, NULL, 0, NULL, UI_A_RIGHT},
    {ID_NONE, UI_LABEL, UI_F_CENTER, {6, 50, 228, 14}, "Its history shows here after a day.",
     NULL, 0, NULL, UI_A_WIDE},
    {ID_OFF_L, UI_LABEL, UI_F_RIGHT, {4, 91, 70, 16}, "Auto-off:", &ui_font_bold, 0, NULL},
    {ID_OFF, UI_POPUP, 0, {80, 91, 110, 16}, "", NULL, 0, &s_off_list},
    {ID_BATT_L, UI_LABEL, UI_F_RIGHT, {4, 109, 70, 16}, "Battery:", &ui_font_bold, 0, NULL},
    {ID_BATT, UI_POPUP, 0, {80, 109, 150, 16}, "", NULL, 0, &s_batt_list},
    {ID_BG_L, UI_LABEL, 0, {6, 128, 228, 14}, "It may wake by itself while off to:",
     &ui_font_bold, 0, NULL},
    {ID_MAIL, UI_CHECK, 0, {12, 143, 220, 14}, "Check for mail", NULL, 0, NULL},
    {ID_WX, UI_CHECK, 0, {12, 158, 220, 14}, "Look for weather alerts", NULL, 0, NULL},
    {ID_BACKUP, UI_CHECK, 0, {12, 173, 220, 14}, "Make a backup at 3 at night", NULL, 0, NULL},
    {ID_NFC, UI_CHECK, 0, {12, 188, 220, 14}, "Answer a tag at its back", NULL, 0, NULL},
    {ID_CELL, UI_CHECK, 0, {12, 203, 220, 14}, "Receive text messages", NULL, 0, NULL},
    {ID_DONE, UI_BUTTON, 0, {6, 218, 44, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_USE, UI_BUTTON, 0, {56, 218, 90, 16}, "Battery Use...", NULL, 0, NULL, UI_A_BOTTOM},
};
static ui_form_t s_form = {.title = "Power", .widgets = s_w,
                           .count = (int)(sizeof(s_w) / sizeof(s_w[0]))};

static void set_on(int id, bool on, bool shown)
{
    ui_form_get(&s_form, (uint16_t)id)->flags =
        (uint8_t)((on ? UI_F_ON : 0) | (shown ? 0 : UI_F_HIDDEN));
}

/* The chart's points and how long the battery lasts, from the power history. */
static void history(int pct, bool plugged)
{
    s_left[0] = '\0';
    s_chart.n = 0;
    size_t mark = os_app_heap_mark();
    powerlog_rec_t *r = os_app_alloc_raw(POWERLOG_MAX * sizeof(*r));
    int n = r ? powerlog_read(r, POWERLOG_MAX) : 0;
    int64_t now = hal_rtc_get();
    int first = 0;
    while (first < n && (r[first].percent < 0 || now - r[first].time > SPAN_MAX)) {
        first++;
    }
    if (first < n && now - r[first].time >= 86400) {
        int64_t from = r[first].time, span = now - from;
        int at = first, v = r[first].percent;
        for (int i = 0; i < POINTS; i++) {
            int64_t t = from + span * i / (POINTS - 1);
            for (; at < n && r[at].time <= t; at++) {
                v = r[at].percent >= 0 ? r[at].percent : v;
            }
            s_v[i] = (int16_t)v;
        }
        s_chart.n = POINTS;
        int days = (int)((span + 43200) / 86400);
        snprintf(s_from, sizeof(s_from), days == 1 ? tr("%d day ago") : tr("%d days ago"), days);
    }
    int hours = n > 0 && !plugged ? powerlog_hours_left(r, n, pct) : -1;
    if (hours >= 48) {
        snprintf(s_left, sizeof(s_left), tr("about %d days left"), (hours + 12) / 24);
    } else if (hours >= 0) {
        snprintf(s_left, sizeof(s_left), tr("about %d hours left"), hours);
    }
    os_app_heap_release(mark);
}

static void show(void)
{
    unsigned p = hal_power_source();
    bool plugged = p & (HAL_PWR_USB | HAL_PWR_WIRELESS);
    const char *from = p & HAL_PWR_WIRELESS ? tr("on the pad") : tr("from USB");
    int pct = battery_percent();
    char level[16] = "";
    if (pct >= 0) {
        snprintf(level, sizeof(level), ", %d%%", pct);
    }
    if (!plugged) {
        snprintf(s_bat, sizeof(s_bat), tr("On battery%s"), level);
    } else if (p & HAL_PWR_FULL) {
        snprintf(s_bat, sizeof(s_bat), tr("Charged, %s"), from);
    } else if (p & HAL_PWR_FAULT) { /* too hot or cold, input too high... */
        snprintf(s_bat, sizeof(s_bat), "%s", tr("Not charging: charger fault"));
    } else if (p & HAL_PWR_CHARGING) {
        snprintf(s_bat, sizeof(s_bat), tr("Charging %s%s"), from, level);
    } else {
        snprintf(s_bat, sizeof(s_bat), tr("Powered %s%s"), from, level);
    }
    history(pct, plugged);
    ui_form_get(&s_form, ID_LEFT)->flags = (uint8_t)(UI_F_RIGHT | (s_left[0] ? 0 : UI_F_HIDDEN));
    bool chart = s_chart.n > 0;
    ui_form_get(&s_form, ID_CHART)->flags = chart ? 0 : UI_F_HIDDEN;
    ui_form_get(&s_form, ID_FROM)->flags = chart ? 0 : UI_F_HIDDEN;
    ui_form_get(&s_form, ID_TO)->flags = (uint8_t)(UI_F_RIGHT | (chart ? 0 : UI_F_HIDDEN));
    ui_form_get(&s_form, ID_NONE)->flags = (uint8_t)(UI_F_CENTER | (chart ? UI_F_HIDDEN : 0));

    int secs = (int)cfg_get_int("power.auto_off", OS_AUTO_OFF_DEFAULT);
    s_off_list.sel = (int16_t)(secs <= 60 ? 0 : secs <= 120 ? 1 : 2);
    ui_form_get(&s_form, ID_OFF)->text = s_off_items[s_off_list.sel];
    s_batt_list.sel = (int16_t)launcher_battery_style();
    ui_form_get(&s_form, ID_BATT)->text = s_batt_items[s_batt_list.sel];

    set_on(ID_MAIL, mail_acct_count() && mail_prefs()->auto_sync, true);
    set_on(ID_WX, wxwatch_enabled(), true);
    set_on(ID_BACKUP, backup_enabled(), true);
    set_on(ID_NFC, cfg_get_bool("nfc.wake", false), hal_nfc_present());
    set_on(ID_CELL, cell_on(), part_src(PDA_FEAT_CELLULAR) != 0);
    ui_form_get(&s_form, ID_CELL)->r.y = hal_nfc_present() ? 203 : 188;
    s_form.track = -1;
    ui_form_draw(&s_form);
}

static void set_mail(bool on)
{
    if (!mail_acct_count()) {
        ui_alert(UI_ALERT_INFO, "Power", "Add an account in Mail first.", "OK");
        return;
    }
    mail_prefs_t m = *mail_prefs();
    m.auto_sync = on;
    mail_prefs_set(&m);
}

static void handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW || e->type == EVT_POWER || e->type == EVT_FEATURE) {
        show();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_OFF && e->ctl.value >= 0 &&
        e->ctl.value < 3) {
        cfg_set_int("power.auto_off", s_secs[e->ctl.value]); /* saved when the page closes */
        ui_form_get(&s_form, ID_OFF)->text = s_off_items[e->ctl.value];
        ui_form_draw_widget(&s_form, ID_OFF);
    }
    if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_BATT && e->ctl.value >= 0 &&
        e->ctl.value < 4) { /* how the launcher's title row shows it */
        launcher_set_battery_style(e->ctl.value);
        ui_form_get(&s_form, ID_BATT)->text = s_batt_items[e->ctl.value];
        ui_form_draw_widget(&s_form, ID_BATT);
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    bool on = e->ctl.value != 0;
    switch (e->ctl.id) {
    case ID_MAIL:
        set_mail(on);
        show();
        break;
    case ID_WX:
        if (on && !wxwatch_available()) {
            ui_alert(UI_ALERT_INFO, "Power",
                     "The weather service in use has no alerts. Choose another in Weather's "
                     "settings.",
                     "OK");
            show();
        } else {
            wxwatch_set_enabled(on);
        }
        break;
    case ID_BACKUP:
        backup_set_enabled(on);
        break;
    case ID_NFC:
        cfg_set_bool("nfc.wake", on);
        break;
    case ID_CELL:
        if (on && air_refuses()) {
            show();
            break;
        }
        cell_set_on(on);
        break;
    case ID_DONE:
        settings_page_done();
        break;
    case ID_USE:
        os_switch_app(&battuse_app);
        break;
    default:
        break;
    }
}

const os_app_t power_app = {
    .name = "setpower",
    .title = "Power",
    .start = show,
    .handle = handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
