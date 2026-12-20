/*
 * call_screen.c — the call that is going on, over whatever was showing. Its keys:
 *
 *   ringing   Call or OK answers; the right soft key or End turns it down; the left soft key, a
 *             volume key or any other silences it
 *   talking   the number keys send tones; left: mute; OK: speakerphone; right: put away (the Call
 *             key brings it back); End hangs up
 */
#include "apps/calls/calls.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/call.h"
#include "os/keypad.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

#define TONES 18

static char s_tones[TONES + 1];
static int s_vol;          /* shown for a moment when it changes */
static uint64_t s_vol_end;

static void line(const ui_font_t *f, int y, const char *s, ui_color_t c)
{
    int w = ui_fb_width() - 12;
    int tw = ui_text_width(f, s);
    ui_text_draw_trunc(f, tw > w ? 6 : (ui_fb_width() - tw) / 2, y, s, w, c);
}

/* A word in a dark rounded box. Returns its width. */
static int badge(int x, int y, const char *s, bool draw)
{
    int w = ui_text_width(&ui_font_bold, s) + 14;
    if (draw) {
        ui_fill_round_rect(ui_rect(x, y, w, 18), 4, ui_role(UI_ROLE_SELECT_BG));
        ui_draw_text_centered(&ui_font_bold, ui_rect(x, y, w, 18), s, ui_role(UI_ROLE_SELECT_TEXT));
    }
    return w;
}

static void draw(void)
{
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    int w = ui_fb_width(), h = ui_app_height();
    call_state_t st = call_state();
    ui_fb_fill_rect(0, 0, w, h, ui_role(UI_ROLE_FORM_BG));
    ui_fb_fill_rect(0, 0, w, 3, ui_role(UI_ROLE_TITLE_BG));
    int top = h / 2 - 118;
    icon_calls(w / 2 - 16, top, false);
    line(&ui_font_large, top + 42, call_status(), fg);
    const char *who = call_who();
    line(ui_font_fit(&ui_font_large, who, w - 12), top + 72, who, fg);
    if (call_number()[0] && strcmp(who, call_number())) {
        line(&ui_font_std, top + 98, call_number(), fg);
    }
    if (st == CALL_ACTIVE || st == CALL_DIALING || st == CALL_ALERTING) {
        const char *b[2] = {call_muted() ? tr("Muted") : NULL, call_speaker() ? tr("Speakerphone") : NULL};
        for (int pass = 0, x = 0; pass < 2; pass++) {
            int at = x;
            for (int i = 0; i < 2; i++) {
                if (b[i]) {
                    at += badge(at, top + 122, b[i], pass == 1) + 8;
                }
            }
            x = (w - (at - 8)) / 2;
        }
        line(&ui_font_large, top + 148, s_tones, fg);
    }
    if (call_waiting()) {
        char t[64];
        snprintf(t, sizeof(t), tr("%.36s is calling"), call_waiting());
        line(&ui_font_bold, top + 176, t, fg);
    }
    char vol[32] = "";
    if (hal_time_ms() < s_vol_end) {
        snprintf(vol, sizeof(vol), tr("Volume %d%%"), call_volume() * 100 / CALL_VOL_MAX);
    }
    line(&ui_font_std, top + 194, vol, fg);
    const char *hint = st == CALL_INCOMING ? "Call answers, End turns it down."
                       : st == CALL_ENDED  ? ""
                                           : "End hangs up. Closing the phone does too.";
    line(&ui_font_small, h - 16, tr(hint), fg);
}

static const ui_soft_t *names(void)
{
    static ui_soft_t n;
    switch (call_state()) {
    case CALL_INCOMING:
        n = (ui_soft_t){"Silence", "Answer", "Decline"};
        break;
    case CALL_ACTIVE:
        n = (ui_soft_t){call_muted() ? "Unmute" : "Mute", call_speaker() ? "Earpiece" : "Speaker", "Hide"};
        break;
    case CALL_DIALING:
    case CALL_ALERTING:
        n = (ui_soft_t){"", call_speaker() ? "Earpiece" : "Speaker", "Hide"};
        break;
    default:
        n = (ui_soft_t){"", "", ""};
        break;
    }
    return &n;
}

/* True: put away. */
static bool key(const evt_t *e)
{
    uint16_t k = e->key.code;
    bool in = call_ringing();
    if (e->type == EVT_CHAR) {
        if (k == '\n') {
            if (in) {
                call_answer();
            } else {
                call_set_speaker(!call_speaker());
            }
        } else if (call_state() == CALL_ACTIVE && k < 128 && strchr("0123456789*#", (char)k)) {
            call_tone((char)k);
            size_t n = strlen(s_tones);
            if (n == TONES) {
                memmove(s_tones, s_tones + 1, --n);
            }
            s_tones[n] = (char)k;
            s_tones[n + 1] = '\0';
        }
    } else if (k == KEY_SOFT1) {
        if (in) {
            call_silence();
        } else {
            call_set_muted(!call_muted());
        }
    } else if (k == KEY_BACK) {
        if (in) {
            call_hangup();
        } else {
            return call_state() != CALL_ENDED;
        }
    }
    return false;
}

bool call_screen_run(void)
{
    bool saved = ui_fb_save_rows(0, ui_app_height() - 1);
    const ui_soft_t *soft = ui_soft();
    bool dial = keypad_dial(), away = false;
    keypad_want_dial(true);
    s_tones[0] = '\0';
    s_vol = call_volume();
    s_vol_end = 0;
    while (!away && call_state() != CALL_NONE) {
        if (call_volume() != s_vol) {
            s_vol = call_volume();
            s_vol_end = hal_time_ms() + 2000;
        }
        ui_soft_set(names());
        draw();
        int32_t wait = call_wait_ms();
        wait = wait < 0 || wait > 1000 ? 1000 : wait;
        evt_t e;
        if (!ui_modal_get(&e, wait)) {
            break; /* the app stops, or the screen goes dark: it opens again after */
        }
        if (e.type == EVT_CHAR || e.type == EVT_KEY_DOWN) {
            away = key(&e);
        } else if (e.type == EVT_NIL) {
            alarm_check(); /* a long call doesn't hide them */
        }
    }
    keypad_want_dial(dial);
    ui_soft_set(soft);
    if (saved) {
        ui_fb_restore_rows();
    } else {
        evt_post_simple(EVT_REDRAW);
    }
    return away;
}
