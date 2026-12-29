/*
 * desksync — Settings ▸ Desktop Sync: syncing with Almanac Desktop over Wi-Fi (os/linknet.h,
 * docs/link.md "Over Wi-Fi").
 *
 * On/Off is the user's choice (setting wifisync.on); while on and joined to Wi-Fi the device
 * listens and announces itself on the network. Pair Computer... accepts one computer: it shows
 * the same 6-digit code as the computer, and the user taps Pair when they match. The list holds
 * the computers paired (up to four); Forget... unpairs one.
 */
#include "apps/desksync/desksync.h"

#include <stdio.h>
#include <string.h>

#include "apps/settings/settings.h"
#include "hal.h"
#include "os/bt.h"
#include "os/linknet.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"
#include "pda.h"

enum {
    ID_L = 1,
    ID_ON,
    ID_OFF,
    ID_STATUS,
    ID_PCS_L,
    ID_LIST,
    ID_NOTE,
    ID_DONE,
    ID_PAIR,
    ID_FORGET,
};
enum { W_ON = 1, W_OFF = 2, W_PAIR = 8, W_FORGET = 9 };

static linknet_pc_t s_pcs[LINKNET_PCS];
static char s_rows[LINKNET_PCS][LINKNET_NAME + 16];
static const char *s_items[LINKNET_PCS];
static int s_count;
static char s_status[96];

static ui_list_t s_list = {.items = s_items, .sel = -1};

static ui_widget_t s_w[] = {
    {ID_L, UI_LABEL, 0, {6, 21, 106, 16}, "Sync over Wi-Fi:", &ui_font_bold, 0, NULL},
    {ID_ON, UI_PUSH, 0, {116, 20, 40, 16}, "On", NULL, 1, NULL},
    {ID_OFF, UI_PUSH, 0, {155, 20, 40, 16}, "Off", NULL, 1, NULL},
    {ID_STATUS, UI_LABEL, 0, {6, 40, 228, 24}, s_status, &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {ID_PCS_L, UI_LABEL, 0, {6, 68, 200, 14}, "Paired computers:", &ui_font_bold, 0, NULL},
    {ID_LIST, UI_LIST, 0, {6, 84, 228, 56}, NULL, NULL, 0, &s_list, UI_A_WIDE},
    {ID_NOTE, UI_LABEL, 0, {6, 148, 228, 60},
     "Almanac Desktop finds this Almanac on the same Wi-Fi network. Pair a computer once; after "
     "that it can sync whenever both are on. Everything sent is encrypted.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {ID_DONE, UI_BUTTON, 0, {6, 216, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_PAIR, UI_BUTTON, 0, {52, 216, 100, 16}, "Pair Computer...", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_FORGET, UI_BUTTON, 0, {158, 216, 70, 16}, "Forget...", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
};

static void list_note(ui_form_t *f);
static ui_form_t s_form = {.title = "Desktop Sync",
                           .widgets = s_w,
                           .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
                           .draw = list_note};

static void list_note(ui_form_t *f)
{
    (void)f;
    if (s_count == 0) {
        ui_rect_t r = s_w[5].r;
        ui_text_draw(&ui_font_std, r.x + 6, r.y + 6, tr("None yet."), ui_role(UI_ROLE_TEXT));
    }
}

static void sync(void)
{
    bool on = linknet_enabled();
    s_w[W_ON].flags = on ? UI_F_ON : 0;
    s_w[W_OFF].flags = on ? 0 : UI_F_ON;
    char addr[24], who[LINKNET_NAME];
    if (!on) {
        snprintf(s_status, sizeof(s_status), "%s", tr("Off. Computers can't find this Almanac."));
    } else if (linknet_connected(who, sizeof(who))) {
        snprintf(s_status, sizeof(s_status), tr("Connected to %s."), who);
    } else if (linknet_listening() && hal_wifi_address(addr, sizeof(addr))) {
        snprintf(s_status, sizeof(s_status), tr("On, as \"%s\" at %s."), bt_name(), addr);
    } else {
        snprintf(s_status, sizeof(s_status), "%s",
                 tr("On. Waiting for Wi-Fi. Connect to a network in Wi-Fi settings."));
    }
    s_count = linknet_pcs(s_pcs, LINKNET_PCS);
    if (s_count < 0 || s_count > LINKNET_PCS) {
        s_count = 0;
    }
    char now[LINKNET_NAME];
    bool conn = linknet_connected(now, sizeof(now));
    for (int i = 0; i < s_count && i < LINKNET_PCS; i++) {
        snprintf(s_rows[i], sizeof(s_rows[i]), "%s%s", s_pcs[i].name,
                 conn && !strcmp(now, s_pcs[i].name) ? tr(" (connected)") : "");
        s_items[i] = s_rows[i];
    }
    s_list.count = (int16_t)s_count;
    s_list.sel = -1;
    s_w[W_FORGET].flags = s_count ? 0 : UI_F_DISABLED;
}

static void refresh(void)
{
    sync();
    ui_form_draw(&s_form);
}

/* ---- Pairing ----------------------------------------------------------------------------- */

enum { ID_P_PAIR = 1, ID_P_CANCEL };
static char s_p_text[200];
static char s_p_code[12]; /* "123 456", or "" */
static ui_widget_t s_pw[] = {
    {ID_P_PAIR, UI_BUTTON, UI_F_DISABLED, {6, 216, 44, 16}, "Pair", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_P_CANCEL, UI_BUTTON, 0, {56, 216, 52, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};
static void pair_draw(ui_form_t *f);
static ui_form_t s_pform = {.title = "Pair Computer", .widgets = s_pw, .count = 2, .draw = pair_draw};

static int s_line_y;

static void say_line(void *ctx, const char *start, int len)
{
    (void)ctx;
    ui_text_draw_n(&ui_font_std, 8, s_line_y, start, len, ui_role(UI_ROLE_TEXT));
    s_line_y += ui_font_std.line_height + 2;
}

static void pair_draw(ui_form_t *f)
{
    (void)f;
    s_line_y = 30;
    ui_text_wrap(&ui_font_std, s_p_text, ui_app_width() - 16, say_line, NULL);
    if (s_p_code[0]) {
        int w = ui_text_width(&ui_font_large, s_p_code);
        ui_text_draw(&ui_font_large, (ui_app_width() - w) / 2, 110, s_p_code,
                     ui_role(UI_ROLE_TEXT));
    }
}

static void pair_say(const char *msg)
{
    snprintf(s_p_text, sizeof(s_p_text), "%s", msg);
    ui_form_draw(&s_pform);
}

static void pair_computer(void)
{
    if (hal_wifi_state() != HAL_WIFI_CONNECTED) {
        ui_alert(UI_ALERT_WARNING, "Pair Computer",
                 "Connect to Wi-Fi first. The computer must be on the same network.",
                 "OK");
        return;
    }
    if (!linknet_enabled()) {
        linknet_set_enabled(true); /* pairing means the user wants it */
    }
    s_pform.track = -1;
    s_p_code[0] = '\0';
    s_pw[0].flags = UI_F_DISABLED;
    char line[200];
    snprintf(line, sizeof(line),
             tr("On the computer, open Almanac Desktop and choose File, Sync over Wi-Fi.... "
                "Then choose this Almanac, \"%s\", and Pair."),
             bt_name());
    pair_say(line);
    linknet_pairing(true);

    int result = -1; /* -1 open, 0 not paired, 1 paired, 2 cancelled */
    char name[LINKNET_NAME] = "";
    evt_t e;
    while (result < 0 && ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&s_pform);
        } else if (e.type == EVT_LINKNET && e.ctl.id == LINKNET_EV_CODE) {
            uint32_t code;
            if (linknet_pairing_code(&code, name, sizeof(name))) {
                snprintf(s_p_code, sizeof(s_p_code), "%03lu %03lu", (unsigned long)(code / 1000),
                         (unsigned long)(code % 1000));
                s_pw[0].flags = 0;
                snprintf(line, sizeof(line),
                         tr("\"%s\" wants to pair. Tap Pair if the computer shows the same "
                            "number:"),
                         name);
                pair_say(line);
            }
        } else if (e.type == EVT_LINKNET && e.ctl.id == LINKNET_EV_PAIRED) {
            result = e.ctl.value ? 1 : 0;
        } else if (!ui_form_handle(&s_pform, &e) && e.type == EVT_CTL_SELECT) {
            if (e.ctl.id == ID_P_PAIR && s_p_code[0]) {
                s_pw[0].flags = UI_F_DISABLED;
                pair_say(tr("Waiting for the computer..."));
                linknet_pairing_answer(true);
            } else if (e.ctl.id == ID_P_CANCEL) {
                linknet_pairing_answer(false);
                result = 2;
            }
        }
    }
    linknet_pairing(false);
    evt_post_simple(EVT_REDRAW);
    if (result == 1) {
        char msg[160];
        snprintf(msg, sizeof(msg), tr("Paired with %s. It syncs over Wi-Fi whenever both are on."),
                 name);
        ui_alert(UI_ALERT_INFO, "Pair Computer", msg, "OK");
    } else if (result == 0) {
        ui_alert(UI_ALERT_ERROR, "Pair Computer",
                 "The computer was not paired. Check that both show the same number, then try "
                 "again.",
                 "OK");
    }
}

static void forget(void)
{
    if (s_count == 0) {
        return;
    }
    const char *items[LINKNET_PCS];
    for (int i = 0; i < s_count; i++) {
        items[i] = s_pcs[i].name;
    }
    int k = s_count == 1 ? 0 : ui_choose(tr("Forget which computer?"), items, s_count, 0);
    if (k < 0) {
        return;
    }
    char msg[120];
    snprintf(msg, sizeof(msg), tr("Forget %s? You'll need to pair it again to sync."), s_pcs[k].name);
    if (ui_alert(UI_ALERT_CONFIRM, "Forget", msg, "Forget|Cancel") == 0) {
        linknet_forget(s_pcs[k].id);
    }
}

/* ---- App ----------------------------------------------------------------------------------- */

static void ds_start(void)
{
    s_form.track = -1;
    refresh();
}

static void ds_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW || e->type == EVT_WIFI || e->type == EVT_LINKNET) {
        refresh();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT) {
        switch (e->ctl.id) {
        case ID_ON:
            linknet_set_enabled(true);
            refresh();
            break;
        case ID_OFF:
            linknet_set_enabled(false);
            refresh();
            break;
        case ID_DONE:
            settings_page_done();
            break;
        case ID_PAIR:
            pair_computer();
            refresh();
            break;
        case ID_FORGET:
            forget();
            refresh();
            break;
        default:
            break;
        }
    }
}

const os_app_t desksync_app = {
    .name = "desksync",
    .title = "Desktop Sync",
    .start = ds_start,
    .handle = ds_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
