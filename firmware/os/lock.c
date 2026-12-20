/*
 * lock.c — the device lock (lock.h): the lock screen, a hidden OS screen.
 */
#include "os/lock.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/call.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/exp.h"
#include "os/part.h"
#include "os/fprint.h"
#include "os/priv.h"
#include "os/tr.h"
#include "os/tz.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/form.h"

#define TAG "lock"

enum { ID_UNLOCK = 1, ID_STATUS };

static bool s_active;
static const os_app_t *s_target;
static char s_status[64];

static void lock_draw(ui_form_t *f);

static ui_widget_t s_w[] = {
    {ID_UNLOCK,
     UI_BUTTON,
     0,
     {84, 196, 72, 18},
     "Unlock",
     &ui_font_bold,
     0,
     NULL,
     UI_A_BOTTOM | UI_A_HCENTER},
    {ID_STATUS,
     UI_LABEL,
     UI_F_CENTER,
     {4, 220, 232, 16},
     "",
     NULL,
     0,
     NULL,
     UI_A_BOTTOM | UI_A_WIDE},
};

static ui_form_t s_form = {.widgets = s_w, .count = 2, .draw = lock_draw};

bool lock_enabled(void)
{
    return cfg_get_bool("sec.lock", false) && priv_has_password();
}

void lock_set_enabled(bool on)
{
    cfg_set_bool("sec.lock", on);
}

bool lock_active(void)
{
    return s_active;
}

const os_app_t *lock_wrap(const os_app_t *app)
{
    /* The Digitizer runs first on a new panel: without it no one could tap the password. */
    if (!app || !lock_enabled() || app == &os_lock_app || !strcmp(app->name, "digitizer")) {
        return app;
    }
    s_target = app;
    s_active = true;
    return &os_lock_app;
}

const char *lock_resume_name(const os_app_t *app)
{
    return app == &os_lock_app && s_target ? s_target->name : app->name;
}

/* ---- The screen ---- */

static void draw_padlock(int cx, int y, ui_color_t c, ui_color_t bg)
{
    /* the shackle: a thick arch */
    ui_fill_circle(cx, y + 12, 11, c);
    ui_fill_circle(cx, y + 12, 7, bg);
    ui_fb_fill_rect(cx - 11, y + 12, 4, 8, c);
    ui_fb_fill_rect(cx + 7, y + 12, 4, 8, c);
    ui_fb_fill_rect(cx - 7, y + 12, 14, 8, bg);
    /* the body and its keyhole */
    ui_fb_fill_rect(cx - 15, y + 20, 30, 22, c);
    ui_fill_circle(cx, y + 28, 3, bg);
    ui_fb_fill_rect(cx - 1, y + 29, 3, 7, bg);
}

static void hint_line(void *ctx, const char *start, int len)
{
    int *y = ctx;
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    int w = ui_text_width_n(&ui_font_std, start, len);
    ui_text_draw_n(&ui_font_std, (ui_fb_width() - w) / 2, *y, start, len, fg);
    *y += 14;
}

static void lock_draw(ui_form_t *f)
{
    (void)f;
    int w = ui_fb_width(), h = ui_app_height(); /* the form has cleared it */
    ui_color_t fg = ui_role(UI_ROLE_TEXT), bg = ui_role(UI_ROLE_FORM_BG);
    int64_t t = tz_now();
    dt_t d;
    dt_from_secs(t, &d);
    char time[16], date[40];
    dt_format_time(d.hour, d.min, time, sizeof(time));
    dt_format_date_long(d.year, d.month, d.day, date, sizeof(date));
    int top = h / 2 - 108 > 0 ? h / 2 - 108 : 0; /* centred on taller screens */
    ui_draw_text_centered(&ui_font_large, ui_rect(0, top + 14, w, 24), time, fg);
    ui_draw_text_centered(&ui_font_std, ui_rect(0, top + 44, w, 14), date, fg);
    draw_padlock(w / 2, top + 70, fg, bg);
    ui_draw_text_centered(&ui_font_bold, ui_rect(0, top + 120, w, 16), "Locked", fg);
    const char *hint = fprint_usable() ? "Touch the fingerprint reader, or tap Unlock "
                                         "and enter the password."
                                       : "Tap Unlock and enter the password.";
    int y = top + 142;
    ui_text_wrap(&ui_font_std, hint, w - 24, hint_line, &y);
}

static void set_status(const char *s)
{
    snprintf(s_status, sizeof(s_status), "%s", s);
    ui_form_set_text(&s_form, ID_STATUS, s_status);
}

static void tick_minute(void)
{
    int64_t t = tz_now();
    int left = 60 - (int)(t % 60);
    os_set_timeout(left * 1000);
}

static void unlocked(void)
{
    LOG_I(TAG, "unlocked");
    s_active = false;
    fprint_scan(false);
    os_switch_app(s_target ? s_target : os_home());
}

static void ask_password(void)
{
    if (priv_unlock()) { /* the password, or a finger while it asks */
        unlocked();
        return;
    }
    ui_form_draw(&s_form);
}

static void lock_start(void)
{
    s_active = true;
    s_status[0] = '\0';
    s_w[1].text = s_status;
    ui_form_draw(&s_form);
    fprint_scan(fprint_usable());
    tick_minute();
}

/* The Call key on a locked phone: emergency numbers only. */
static void emergency(void)
{
    char n[SMS_NUM_MAX] = "";
    if (ui_prompt_tel("Emergency Call", "Number:", n, sizeof(n))) {
        const char *no = call_is_emergency(n) ? call_dial(n) : "Only emergency numbers can be called while the phone is locked.";
        if (no) {
            ui_alert(UI_ALERT_INFO, "Emergency Call", no, "OK");
        }
        call_show();
    }
    ui_form_draw(&s_form);
}

static void lock_handle(const evt_t *e)
{
    if (e->type == EVT_KEY_DOWN && e->key.code == KEY_CALL && call_can()) {
        emergency();
        return;
    }
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_form);
        return;
    }
    if (part_news(e)) {
        if (e->ctl.id == FPRINT_EV_MATCH) {
            unlocked();
        } else if (e->ctl.id == FPRINT_EV_NOMATCH) {
            char b[64];
            int left = FPRINT_TRIES - e->ctl.value;
            if (left > 0) {
                snprintf(b, sizeof(b), "Not recognised. %d %s left.", left,
                         left == 1 ? "try" : "tries");
            } else {
                snprintf(b, sizeof(b), "Too many tries: enter the password.");
            }
            set_status(b);
        } else if (e->ctl.id == FPRINT_EV_CHANGED || e->ctl.id == EXP_EV_REMOVED ||
                   e->ctl.id == EXP_EV_READY) {
            fprint_scan(fprint_usable());
            ui_form_draw(&s_form);
        }
        return;
    }
    if (e->type == EVT_KEY_DOWN && e->key.code == KEY_POWER) {
        os_power_off();
        return;
    }
    if (e->type == EVT_NIL) {
        ui_form_draw(&s_form); /* the clock (a status line is kept) */
        tick_minute();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_UNLOCK) {
        ask_password();
    }
}

static void lock_stop(void)
{
    fprint_scan(false);
}

const os_app_t os_lock_app = {
    .name = "lock",
    .title = "Locked",
    .start = lock_start,
    .handle = lock_handle,
    .stop = lock_stop,
    .flags = OS_APP_HIDDEN | OS_APP_LOCKED,
};
