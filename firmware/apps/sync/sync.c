/*
 * sync — the screen shown while USB sync shares /data with a computer.
 *
 * The OS switches here when a computer configures the device (EVT_USB, HAL_USB_HOST),
 * after the previous app has stopped and saved. start() unmounts the microSD card and
 * shows it to the computer as a drive; stop() hides it again, so whatever app runs next
 * reads the files the computer changed (and the launcher rescans the installed apps). The screen
 * leaves when the computer ejects the drive, when the cable is pulled, or on Disconnect (with a
 * warning, because the computer may still be writing). Home and the app buttons count as
 * Disconnect.
 */
#include "apps/sync/sync.h"

#include "hal.h"
#include "os/alarm.h"
#include "os/pkg.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

enum { ID_ART = 1, ID_DISCONNECT };

static void art_draw(ui_widget_t *w);

static ui_gadget_t s_art = {art_draw, NULL};

static ui_widget_t s_w[] = {
    {ID_ART, UI_GADGET, 0, {0, 18, 240, 190}, NULL, NULL, 0, &s_art},
    {ID_DISCONNECT, UI_BUTTON, 0, {80, 216, 80, 16}, "Disconnect", NULL, 0, NULL},
};

static ui_form_t s_form = {.title = "USB Sync", .widgets = s_w, .count = 2};

static const char s_body[] = "The memory card is open on the computer as a drive: your "
                             "memos, calendar, contacts, to-dos and apps are in its PDA "
                             "folder. Eject it there when you are done.";

typedef struct {
    int y;
} wrap_ctx_t;

static void body_line(void *ctx, const char *start, int len)
{
    wrap_ctx_t *c = ctx;
    char line[64];
    if (len > (int)sizeof(line) - 1) {
        len = (int)sizeof(line) - 1;
    }
    for (int i = 0; i < len; i++) {
        line[i] = start[i];
    }
    line[len] = '\0';
    ui_text_draw(&ui_font_std, 12, c->y, line, ui_role(UI_ROLE_TEXT));
    c->y += ui_font_std.line_height;
}

/* A computer and the device joined by a cable. */
static void art_draw(ui_widget_t *w)
{
    ui_color_t bg = ui_role(UI_ROLE_FORM_BG), ink = ui_role(UI_ROLE_TEXT);
    ui_color_t accent = ui_role(UI_ROLE_ACCENT);
    ui_fb_fill_rect(w->r.x, w->r.y, w->r.w, w->r.h, bg);

    /* Monitor and stand */
    ui_draw_round_rect(ui_rect(40, 30, 64, 46), 3, ink);
    ui_fb_rect(45, 35, 54, 36, ink);
    ui_fb_fill_rect(64, 76, 16, 6, ink);
    ui_fb_fill_rect(54, 82, 36, 3, ink);

    /* Device */
    ui_draw_round_rect(ui_rect(160, 26, 34, 58), 4, ink);
    ui_fb_rect(165, 31, 24, 24, ink);
    ui_fb_hline(165, 62, 24, ink);
    for (int i = 0; i < 4; i++) {
        ui_fill_circle(167 + i * 7, 72, 2, ink);
    }

    /* Cable with arrowheads both ways */
    ui_fb_hline(108, 55, 48, accent);
    ui_fb_hline(108, 56, 48, accent);
    for (int i = 0; i < 5; i++) {
        ui_fb_vline(108 + i, 55 - i, 2 + 2 * i, accent); /* pointing left */
        ui_fb_vline(155 - i, 55 - i, 2 + 2 * i, accent); /* pointing right */
    }

    ui_text_draw(&ui_font_bold, 12, 104, "Connected to a computer", ink);
    wrap_ctx_t c = {124};
    ui_text_wrap(&ui_font_std, s_body, 216, body_line, &c);
}

static void leave(void)
{
    os_switch_app(os_home());
}

static void ask_disconnect(void)
{
    int b = ui_alert(UI_ALERT_WARNING, "Disconnect",
                     "Eject the drive on the computer first. If it is still writing, "
                     "changes may be lost.",
                     "Disconnect|Cancel");
    if (b == 0) {
        leave();
    }
}

static void sync_start(void)
{
    if (!hal_usb_share_card(true)) {
        ui_alert(UI_ALERT_ERROR, "USB Sync", "The memory card could not be read.", "OK");
        leave();
        return;
    }
    ui_form_draw(&s_form);
}

static void sync_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        ui_form_draw(&s_form);
        return;
    }
    if (e->type == EVT_USB && e->ctl.value != HAL_USB_HOST) {
        leave(); /* ejected or unplugged */
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_CTL_SELECT && e->ctl.id == ID_DISCONNECT) {
        ask_disconnect();
    } else if (e->type == EVT_KEY_DOWN &&
               (e->key.code == KEY_HOME || e->key.code == KEY_APP1 || e->key.code == KEY_APP2 ||
                e->key.code == KEY_APP3 || e->key.code == KEY_APP4 || e->key.code == KEY_CALC)) {
        ask_disconnect();
    }
}

static void sync_stop(void)
{
    hal_usb_share_card(false);
    pkg_invalidate();  /* apps may have been added or removed */
    alarm_rearm_all(); /* the computer may have changed the calendar */
}

const os_app_t sync_app = {
    .name = "sync",
    .title = "USB Sync",
    .start = sync_start,
    .handle = sync_handle,
    .stop = sync_stop,
    .flags = OS_APP_HIDDEN | OS_APP_LOCKED | OS_APP_STAY_AWAKE,
};
