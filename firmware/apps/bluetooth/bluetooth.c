/*
 * bluetooth — the Bluetooth screen, opened from Settings.
 *
 * On/Off is the user's choice (os/bt.h) and stays as set when this screen is left. The
 * name is what other Almanacs show when beaming. While on, Look lists the Bluetooth
 * devices nearby; Almanacs (which can receive beams) and keyboards are marked. Tapping a
 * keyboard pairs it (one keyboard at a time). Pair Phone lets a phone (the companion app
 * or the Web Bluetooth sync page, docs/link.md) pair; Forget unpairs any of them.
 * Headphones, earbuds and speakers (Classic Bluetooth, docs/audio-out.md) are found by Look
 * too, after the LE devices; tapping one pairs it and sound plays on it. The Sound line names
 * the one in use; tapping it chooses among those remembered (os/aout.h).
 */
#include "apps/bluetooth/bluetooth.h"

#include <stdio.h>
#include <string.h>

#include "apps/settings/settings.h"
#include "hal.h"
#include "os/aout.h"
#include "os/bt.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"
#include "pda.h"

enum {
    ID_BT_L = 1,
    ID_ON,
    ID_OFF,
    ID_NAME_L,
    ID_NAME,
    ID_STATUS,
    ID_KBD_L,
    ID_KBD,
    ID_KBD_ST,
    ID_PH_L,
    ID_PH,
    ID_PH_ST,
    ID_AUD_L,
    ID_AUD,
    ID_AUD_ST,
    ID_NEAR_L,
    ID_LIST,
    ID_DONE,
    ID_LOOK,
    ID_PAIR_PHONE,
    ID_FORGET,
};
/* Indexes into s_w[] */
enum { W_ON = 1, W_OFF = 2, W_AUD = 13, W_LOOK = 18, W_PAIR_PHONE = 19, W_FORGET = 20 };

static hal_bt_dev_t s_devs[HAL_BT_SCAN_MAX];
static const char *s_items[HAL_BT_SCAN_MAX];
static int s_count;
static bool s_looked; /* a scan finished since this screen opened */
static bool s_look_audio; /* the LE scan is done; headphones are being looked for */
static char s_status[64];
static char s_name[HAL_BT_NAME_MAX + 1];
static char s_kbd[HAL_BT_NAME_MAX + 1];
static char s_kbd_st[16], s_ph[HAL_BT_NAME_MAX + 1], s_ph_st[16];
static char s_aud[HAL_BT_NAME_MAX + 1], s_aud_st[16];

static void draw_dev(int index, ui_rect_t r, bool selected);
static void list_note(ui_form_t *f);
static ui_list_t s_list = {.items = s_items, .sel = -1, .draw_item = draw_dev};
static ui_field_t s_field = {.buf = s_name, .cap = sizeof(s_name), .editable = true};

static ui_widget_t s_w[] = {
    {ID_BT_L, UI_LABEL, 0, {6, 21, 72, 16}, "Bluetooth:", &ui_font_bold, 0, NULL},
    {ID_ON, UI_PUSH, 0, {80, 20, 40, 16}, "On", NULL, 1, NULL},
    {ID_OFF, UI_PUSH, 0, {119, 20, 40, 16}, "Off", NULL, 1, NULL},
    {ID_NAME_L, UI_LABEL, 0, {6, 44, 72, 14}, "Name:", &ui_font_bold, 0, NULL},
    {ID_NAME, UI_FIELD, 0, {80, 44, 154, 14}, NULL, NULL, 0, &s_field, UI_A_WIDE},
    {ID_STATUS, UI_LABEL, 0, {6, 62, 228, 11}, s_status, &ui_font_small, 0, NULL, UI_A_WIDE},
    {ID_KBD_L, UI_LABEL, 0, {6, 80, 72, 14}, "Keyboard:", &ui_font_bold, 0, NULL},
    {ID_KBD, UI_LABEL, 0, {80, 80, 100, 14}, s_kbd, NULL, 0, NULL},
    {ID_KBD_ST, UI_LABEL, 0, {180, 82, 54, 11}, s_kbd_st, &ui_font_small, UI_F_RIGHT, NULL, UI_A_RIGHT},
    {ID_PH_L, UI_LABEL, 0, {6, 96, 72, 14}, "Phone:", &ui_font_bold, 0, NULL},
    {ID_PH, UI_LABEL, 0, {80, 96, 100, 14}, s_ph, NULL, 0, NULL},
    {ID_PH_ST, UI_LABEL, 0, {180, 98, 54, 11}, s_ph_st, &ui_font_small, UI_F_RIGHT, NULL, UI_A_RIGHT},
    {ID_AUD_L, UI_LABEL, 0, {6, 112, 72, 14}, "Sound:", &ui_font_bold, 0, NULL},
    {ID_AUD, UI_LABEL, 0, {80, 112, 100, 14}, s_aud, NULL, 0, NULL},
    {ID_AUD_ST, UI_LABEL, 0, {180, 114, 54, 11}, s_aud_st, &ui_font_small, UI_F_RIGHT, NULL, UI_A_RIGHT},
    {ID_NEAR_L, UI_LABEL, 0, {6, 128, 100, 14}, "Nearby:", &ui_font_bold, 0, NULL},
    {ID_LIST, UI_LIST, 0, {6, 143, 228, 68}, NULL, NULL, 0, &s_list, UI_A_WIDE},
    {ID_DONE, UI_BUTTON, 0, {6, 216, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_LOOK, UI_BUTTON, 0, {52, 216, 40, 16}, "Scan", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_PAIR_PHONE, UI_BUTTON, 0, {96, 216, 72, 16}, "Pair Phone", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_FORGET, UI_BUTTON, 0, {173, 216, 60, 16}, "Forget...", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
};

static ui_form_t s_form = {.title = "Bluetooth",
                           .widgets = s_w,
                           .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
                           .draw = list_note};

/* Name on the left; "Almanac" or "Keyboard" tag and signal bars on the right. */
static void draw_dev(int index, ui_rect_t r, bool selected)
{
    const hal_bt_dev_t *d = &s_devs[index];
    ui_color_t fg = ui_role(selected ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const char *tag = d->pda ? "Almanac" : d->keyboard ? "Keyboard" : d->audio ? tr("Sound") : NULL;
    int ty = ui_text_center_y(&ui_font_std, r.y, r.h);
    int right = r.x + r.w - 8; /* the list's scroll arrows have the last 8 pixels */
    ui_text_draw_trunc(&ui_font_std, r.x + 2, ty, d->name[0] ? d->name : "(Unnamed)",
                       r.w - (tag ? 78 : 30), fg);
    if (tag) {
        int sy = ui_text_center_y(&ui_font_small, r.y, r.h);
        ui_text_draw(&ui_font_small, right - 20 - ui_text_width(&ui_font_small, tag), sy, tag, fg);
    }
    int bars = d->rssi >= -60 ? 4 : d->rssi >= -70 ? 3 : d->rssi >= -80 ? 2 : 1;
    int bx = right - 16, base = r.y + r.h - 2;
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
    ui_text_draw(&ui_font_std, 12, 149, note, ui_role(UI_ROLE_TEXT));
}

static void sync(void)
{
    int st = hal_bt_state();
    bool on = st != HAL_BT_OFF;
    s_w[W_ON].flags = on ? UI_F_ON : 0;
    s_w[W_OFF].flags = on ? 0 : UI_F_ON;
    s_w[W_LOOK].flags = st == HAL_BT_READY ? 0 : UI_F_DISABLED;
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
        snprintf(s_status, sizeof(s_status), "Turning on...");
        break;
    case HAL_BT_SCANNING:
        snprintf(s_status, sizeof(s_status), "Looking around...");
        break;
    case HAL_BT_SENDING:
        snprintf(s_status, sizeof(s_status), "Beaming...");
        break;
    default:
        snprintf(s_status, sizeof(s_status), "On. Other Almanacs can beam to this one.");
        break;
    }

    hal_bt_dev_t kb, ph;
    bool have = bt_keyboard(&kb), have_ph = bt_phone(&ph);
    s_w[W_FORGET].flags = have || have_ph ? 0 : UI_F_DISABLED;
    s_w[W_PAIR_PHONE].flags = st == HAL_BT_READY ? 0 : UI_F_DISABLED;
    snprintf(s_kbd, sizeof(s_kbd), "%s", have ? kb.name : "None");
    snprintf(s_kbd_st, sizeof(s_kbd_st), "%s",
             !have || !on                                 ? ""
             : hal_bt_kbd_state() == HAL_BT_KBD_CONNECTED ? "connected"
                                                          : "asleep");
    snprintf(s_ph, sizeof(s_ph), "%s", have_ph ? ph.name : "None");
    snprintf(s_ph_st, sizeof(s_ph_st), "%s",
             !have_ph || !on                                  ? ""
             : hal_bt_phone_state() == HAL_BT_PHONE_CONNECTED ? "connected"
                                                              : "away");
    hal_bt_dev_t aud[AOUT_BT_MAX];
    int n_aud = aout_bt_list(aud, AOUT_BT_MAX), ast = hal_bt_audio_state();
    if (n_aud) {
        s_w[W_FORGET].flags = 0;
    }
    s_w[W_AUD].kind = n_aud > 1 ? UI_SELECTOR : UI_LABEL; /* a tap chooses another */
    snprintf(s_aud, sizeof(s_aud), "%s", n_aud ? aud[0].name : "None");
    snprintf(s_aud_st, sizeof(s_aud_st), "%s",
             !n_aud || !on                    ? ""
             : ast == HAL_BT_AUDIO_PLAYING    ? "playing"
             : ast == HAL_BT_AUDIO_CONNECTED  ? "connected"
             : ast == HAL_BT_AUDIO_CONNECTING ? "connecting"
                                              : "away");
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

/* ---- Pairing a keyboard ---------------------------------------------------------------- */

enum { ID_P_CANCEL = 1 };
static char s_p_text[3][48];
static char s_p_key[12]; /* the passkey, or "" */
static ui_widget_t s_pw[] = {
    {ID_P_CANCEL, UI_BUTTON, 0, {6, 216, 52, 16}, "Cancel", NULL, 0, NULL, UI_A_BOTTOM},
};
static void pair_draw(ui_form_t *f);
static ui_form_t s_pform = {
    .title = "Pair Keyboard", .widgets = s_pw, .count = 1, .draw = pair_draw};

static void pair_draw(ui_form_t *f)
{
    (void)f;
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    for (int i = 0; i < 3; i++) {
        ui_text_draw(&ui_font_std, 8, 30 + i * 14, s_p_text[i], c);
    }
    if (s_p_key[0]) {
        int w = ui_text_width(&ui_font_large, s_p_key);
        ui_text_draw(&ui_font_large, (ui_app_width() - w) / 2, 100, s_p_key, c);
    }
}

static void pair_say(const char *a, const char *b, const char *c)
{
    snprintf(s_p_text[0], sizeof(s_p_text[0]), "%s", a);
    snprintf(s_p_text[1], sizeof(s_p_text[1]), "%s", b);
    snprintf(s_p_text[2], sizeof(s_p_text[2]), "%s", c);
    ui_form_draw(&s_pform);
}

static const char *pair_error(int rc)
{
    switch (rc) {
    case HAL_BT_E_NOT_FOUND:
        return "did not answer. Check that it is on and in pairing mode, then try again.";
    case HAL_BT_E_AUTH:
        return "refused to pair. If it asked for a number, check that it was typed right.";
    case HAL_BT_E_NOT_KBD:
        return "is not a keyboard that this device can use.";
    default:
        return "could not be paired. Try again.";
    }
}

static void pair(const hal_bt_dev_t *kb)
{
    char msg[160];
    hal_bt_dev_t old;
    if (bt_keyboard(&old)) {
        /* The old keyboard stays paired unless the new one pairs (the HAL then unpairs it). */
        if (!memcmp(old.addr, kb->addr, 6)) {
            snprintf(msg, sizeof(msg), "%.24s is already paired. Pair it again?", kb->name);
        } else {
            snprintf(msg, sizeof(msg), "Pair %.24s instead of %.24s?", kb->name, old.name);
        }
        if (ui_alert(UI_ALERT_CONFIRM, "Pair Keyboard", msg, "Pair|Cancel") != 0) {
            return;
        }
    }
    s_pform.title = "Pair Keyboard";
    s_pform.track = -1;
    s_p_key[0] = '\0';
    char line[48];
    snprintf(line, sizeof(line), "Connecting to %.24s...", kb->name);
    /* No save-behind: the result is shown over this screen, then the Bluetooth screen is
     * repainted with the new state. */
    pair_say(line, "", "");
    hal_bt_kbd_pair(kb);

    int result = HAL_BT_E_FAILED;
    bool done = false, cancelled = false;
    evt_t e;
    while (!done && ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&s_pform);
        } else if (e.type == EVT_BT && e.ctl.id == HAL_BT_EV_PASSKEY) {
            snprintf(s_p_key, sizeof(s_p_key), "%06lu",
                     (unsigned long)(hal_bt_passkey() % 1000000u));
            snprintf(line, sizeof(line), "On %.24s, type this number,", kb->name);
            pair_say(line, "then press Enter:", "");
        } else if (e.type == EVT_BT && e.ctl.id == HAL_BT_EV_PAIRED) {
            result = e.ctl.value;
            done = true;
        } else if (!ui_form_handle(&s_pform, &e) && e.type == EVT_CTL_SELECT &&
                   e.ctl.id == ID_P_CANCEL) {
            hal_bt_kbd_cancel(); /* HAL_BT_EV_PAIRED follows */
            cancelled = true;
            s_p_key[0] = '\0';
            pair_say("Stopping...", "", "");
        }
    }
    evt_post_simple(EVT_REDRAW);
    if (!done) {
        hal_bt_kbd_cancel(); /* the app is stopping */
        return;
    }
    if (result == HAL_BT_OK) {
        hal_bt_dev_t got = *kb;
        hal_bt_kbd_device(&got); /* its identity address, if it gave one */
        snprintf(got.name, sizeof(got.name), "%s", kb->name);
        bt_keyboard_paired(&got);
        snprintf(msg, sizeof(msg), "%.24s is paired. You can type with it now.", kb->name);
        ui_alert(UI_ALERT_INFO, "Pair Keyboard", msg, "OK");
    } else if (!cancelled) {
        snprintf(msg, sizeof(msg), "%.24s %s", kb->name, pair_error(result));
        ui_alert(UI_ALERT_ERROR, "Pair Keyboard", msg, "OK");
    }
}

/* ---- Pairing headphones ---------------------------------------------------------------- */

static void pair_audio(const hal_bt_dev_t *d)
{
    char msg[160], line[48];
    s_pform.title = "Pair Headphones";
    s_pform.track = -1;
    s_p_key[0] = '\0';
    snprintf(line, sizeof(line), "Connecting to %.24s...", d->name);
    pair_say(line, "If it does not answer, put it in", "pairing mode and try again.");
    hal_bt_audio_pair(d);
    int result = HAL_BT_E_FAILED;
    bool done = false, cancelled = false;
    evt_t e;
    while (!done && ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&s_pform);
        } else if (e.type == EVT_BT && e.ctl.id == HAL_BT_EV_AUDIO_PAIRED) {
            result = e.ctl.value;
            done = true;
        } else if (e.type == EVT_BT && e.ctl.id == HAL_BT_EV_STATE && e.ctl.value == HAL_BT_OFF) {
            done = true;
        } else if (!ui_form_handle(&s_pform, &e) && e.type == EVT_CTL_SELECT &&
                   e.ctl.id == ID_P_CANCEL) {
            done = cancelled = true; /* its answer, if it comes, is not waited for */
        }
    }
    evt_post_simple(EVT_REDRAW);
    if (!done || cancelled) {
        return;
    }
    if (result == HAL_BT_OK) {
        aout_bt_paired(d);
        snprintf(msg, sizeof(msg), "%.24s is paired. Sound plays on it while it is connected.",
                 d->name);
        ui_alert(UI_ALERT_INFO, "Pair Headphones", msg, "OK");
    } else {
        snprintf(msg, sizeof(msg), "%.24s %s", d->name, pair_error(result));
        ui_alert(UI_ALERT_ERROR, "Pair Headphones", msg, "OK");
    }
}

/* The remembered headphones: which to use. */
static void choose_audio(void)
{
    hal_bt_dev_t aud[AOUT_BT_MAX];
    const char *items[AOUT_BT_MAX];
    int n = aout_bt_list(aud, AOUT_BT_MAX);
    for (int i = 0; i < n; i++) {
        items[i] = aud[i].name;
    }
    int k = n > 1 ? ui_choose("Headphones", items, n, 0) : -1;
    if (k > 0) {
        aout_bt_use(&aud[k]);
    }
}

/* ---- Pairing a phone ------------------------------------------------------------------- */

static void pair_phone(void)
{
    char msg[160];
    hal_bt_dev_t old;
    if (bt_phone(&old)) {
        snprintf(msg, sizeof(msg), "Pair another phone instead of %.24s?", old.name);
        if (ui_alert(UI_ALERT_CONFIRM, "Pair Phone", msg, "Pair|Cancel") != 0) {
            return;
        }
    }
    s_pform.title = "Pair Phone";
    s_pform.track = -1;
    s_p_key[0] = '\0';
    char line[48];
    snprintf(line, sizeof(line), "connect to \"%.24s\".", bt_name());
    /* No save-behind: the result is shown over this screen, then the Bluetooth screen is
     * repainted with the new state. */
    pair_say("On the phone, open the Almanac app", "or the sync page in Chrome, then", line);
    hal_bt_phone_pair(true);

    int result = HAL_BT_E_FAILED;
    bool done = false;
    evt_t e;
    while (!done && ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&s_pform);
        } else if (e.type == EVT_BT && e.ctl.id == HAL_BT_EV_PASSKEY) {
            snprintf(s_p_key, sizeof(s_p_key), "%06lu",
                     (unsigned long)(hal_bt_passkey() % 1000000u));
            pair_say("Type this number on the phone", "when it asks:", "");
        } else if (e.type == EVT_BT && e.ctl.id == HAL_BT_EV_PHONE_PAIRED) {
            result = e.ctl.value;
            done = true;
        } else if (e.type == EVT_BT && e.ctl.id == HAL_BT_EV_STATE && e.ctl.value == HAL_BT_OFF) {
            done = true; /* Bluetooth went off */
        } else if (!ui_form_handle(&s_pform, &e) && e.type == EVT_CTL_SELECT &&
                   e.ctl.id == ID_P_CANCEL) {
            done = true;
            result = 1; /* cancelled: no message */
        }
    }
    hal_bt_phone_pair(false);
    evt_post_simple(EVT_REDRAW);
    if (!done) {
        return; /* the app is stopping */
    }
    hal_bt_dev_t ph;
    if (result == HAL_BT_OK && hal_bt_phone_device(&ph)) {
        if (!ph.name[0]) {
            snprintf(ph.name, sizeof(ph.name), "Phone");
        }
        bt_phone_paired(&ph);
        snprintf(msg, sizeof(msg), "%.24s is paired. It can now sync and send notifications.",
                 ph.name);
        ui_alert(UI_ALERT_INFO, "Pair Phone", msg, "OK");
    } else if (result != 1) {
        ui_alert(UI_ALERT_ERROR, "Pair Phone",
                 result == HAL_BT_E_AUTH ? "The phone was not paired. If it asked for a "
                                           "number, check that it was typed right."
                                         : "The phone was not paired. Try again.",
                 "OK");
    }
}

static void forget(void)
{
    hal_bt_dev_t devs[2 + AOUT_BT_MAX];
    const char *items[2 + AOUT_BT_MAX];
    char names[2 + AOUT_BT_MAX][HAL_BT_NAME_MAX + 12];
    int kind[2 + AOUT_BT_MAX], n = 0; /* 0 keyboard, 1 phone, 2 headphones */
    if (bt_keyboard(&devs[n])) {
        kind[n++] = 0;
    }
    if (bt_phone(&devs[n])) {
        kind[n++] = 1;
    }
    hal_bt_dev_t aud[AOUT_BT_MAX];
    for (int i = 0, m = aout_bt_list(aud, AOUT_BT_MAX); i < m; i++) {
        devs[n] = aud[i];
        kind[n++] = 2;
    }
    if (n == 0) {
        return;
    }
    static const char *const what[] = {"keyboard", "phone", "sound"};
    for (int i = 0; i < n; i++) {
        snprintf(names[i], sizeof(names[i]), "%s (%s)", devs[i].name, tr(what[kind[i]]));
        items[i] = names[i];
    }
    int k = 0;
    char msg[96];
    if (n > 1) {
        k = ui_choose("Forget Which?", items, n, -1);
        if (k < 0) {
            return;
        }
    }
    snprintf(msg, sizeof(msg), "Unpair %.24s? To use it again, pair it again.", devs[k].name);
    if (ui_alert(UI_ALERT_CONFIRM, "Forget", msg, "Forget|Cancel") != 0) {
        return;
    }
    if (kind[k] == 0) {
        bt_keyboard_forget();
    } else if (kind[k] == 1) {
        bt_phone_forget();
    } else {
        aout_bt_forget(&devs[k]);
    }
}

/* ---- App ------------------------------------------------------------------------------- */

static void bt_start(void)
{
    s_count = 0;
    s_list.count = 0;
    s_list.sel = -1;
    s_looked = false;
    s_look_audio = false;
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
        if (e->ctl.id == HAL_BT_EV_SCAN && !s_look_audio && hal_bt_state() == HAL_BT_READY) {
            s_look_audio = true; /* the LE devices; now headphones (a Classic inquiry) */
            hal_bt_audio_scan();
        } else if (e->ctl.id == HAL_BT_EV_SCAN) {
            s_look_audio = false;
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
    if (e->type == EVT_LST_SELECT && e->ctl.id == ID_LIST && e->ctl.value >= 0 &&
        e->ctl.value < s_count) {
        hal_bt_dev_t d = s_devs[e->ctl.value];
        s_list.sel = -1;
        if (d.keyboard && hal_bt_state() == HAL_BT_READY) {
            save_name();
            pair(&d);
        } else if (d.audio && hal_bt_state() == HAL_BT_READY) {
            save_name();
            pair_audio(&d);
        }
        refresh();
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
            settings_page_done();
            break;
        case ID_AUD:
            choose_audio();
            refresh();
            break;
        case ID_LOOK:
            save_name();
            s_count = 0;
            s_list.count = 0;
            s_look_audio = false;
            hal_bt_scan(false);
            refresh();
            break;
        case ID_PAIR_PHONE:
            save_name();
            pair_phone();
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

/* stop() only saves the name: leaving keeps Bluetooth as the user set it. */
const os_app_t bluetooth_app = {
    .name = "bluetooth",
    .title = "Bluetooth",
    .start = bt_start,
    .handle = bt_handle,
    .stop = bt_stop,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
