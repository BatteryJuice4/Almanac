/*
 * digitizer — calibrates the touch screen: tap the center of three targets in turn.
 *
 * Runs full screen with raw pen readings (hal_touch_raw), so it works however far off the
 * old calibration is. Each target's reading is the average of every sample while the pen
 * is down. Three good taps are saved (os/touchcal.c) and the screen closes; implausible
 * ones (two taps on one target, say) start it again. Any button (or Home) leaves without
 * changing anything, except on a device that has no calibration yet: the silkscreen's Home
 * cannot be tapped from here, and Rev 0 has no Home button.
 */
#include "apps/digitizer/digitizer.h"

#include "apps/settings/settings.h"
#include "apps/welcome/welcome.h"
#include "hal.h"
#include "os/touchcal.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "ui/theme.h"

#define TARGET_R 9 /* circle radius; the cross is twice that */

static int32_t s_raw[6];
static int s_step;     /* target being tapped, 0..2 */
static int64_t s_sx, s_sy;
static int s_samples;
static bool s_retry;   /* the last attempt was rejected */
static bool s_first;   /* no calibration yet: there is no way out but through */

static void draw_target(int i)
{
    int x, y;
    touchcal_target(i, &x, &y);
    ui_color_t c = ui_role(UI_ROLE_TEXT);
    ui_fill_circle(x, y, TARGET_R, c); /* a ring: */
    ui_fill_circle(x, y, TARGET_R - 2, ui_role(UI_ROLE_FORM_BG));
    ui_fb_fill_rect(x - 2 * TARGET_R, y, 4 * TARGET_R + 1, 1, c);
    ui_fb_fill_rect(x, y - 2 * TARGET_R, 1, 4 * TARGET_R + 1, c);
    ui_fill_circle(x, y, 2, ui_role(UI_ROLE_ACCENT));
}

static void draw(void)
{
    int w = ui_fb_width(), h = ui_fb_height();
    ui_fb_fill_rect(0, 0, w, h, ui_role(UI_ROLE_FORM_BG));
    ui_color_t t = ui_role(UI_ROLE_TEXT);
    int y = h * 30 / 100;
    ui_draw_text_centered(&ui_font_bold, ui_rect(0, y, w, 16), "Digitizer", t);
    ui_draw_text_centered(&ui_font_std, ui_rect(0, y + 20, w, 16),
                          s_retry ? "That did not work. Try again:" : "Tap the center of the",
                          t);
    ui_draw_text_centered(&ui_font_std, ui_rect(0, y + 36, w, 16),
                          s_retry ? "tap each target's center." : "target with the stylus.", t);
    static const char *const steps[] = {"Target 1 of 3", "Target 2 of 3", "Target 3 of 3"};
    ui_draw_text_centered(&ui_font_small, ui_rect(0, y + 58, w, 11), steps[s_step], t);
    if (!s_first) {
        ui_draw_text_centered(&ui_font_small, ui_rect(0, y + 70, w, 11),
                              "Any button leaves it as it was.", t);
    }
    draw_target(s_step);
}

static void restart(void)
{
    s_step = 0;
    s_samples = 0;
    os_touch_raw(true);
}

static void dg_start(void)
{
    s_first = touchcal_needed();
    s_retry = false;
    restart();
    draw();
}

static void leave(void)
{
    os_switch_app(!s_first ? &settings_app : welcome_needed() ? &welcome_app : os_home());
}

static void dg_handle(const evt_t *e)
{
    switch (e->type) {
    case EVT_PEN_DOWN:
        s_sx = s_sy = 0;
        s_samples = 0;
        /* fall through */
    case EVT_PEN_MOVE:
        s_sx += e->pen.x;
        s_sy += e->pen.y;
        s_samples++;
        break;
    case EVT_PEN_UP:
        if (s_samples == 0) {
            break;
        }
        s_raw[2 * s_step] = (int32_t)(s_sx / s_samples);
        s_raw[2 * s_step + 1] = (int32_t)(s_sy / s_samples);
        s_samples = 0;
        if (++s_step < TOUCHCAL_POINTS) {
            draw();
            break;
        }
        os_touch_raw(false);
        if (s_first && welcome_needed()) {
            welcome_postpone(); /* the calibration is the first setting saved */
        }
        if (touchcal_save(s_raw)) {
            leave();
            break;
        }
        s_retry = true;
        restart();
        draw();
        break;
    case EVT_KEY_DOWN:
        if ((e->key.code < KEY_HW_COUNT || e->key.code == KEY_HOME) && !s_first) {
            leave();
        }
        break;
    case EVT_REDRAW:
        draw();
        break;
    default:
        break;
    }
}

static void dg_stop(void)
{
    os_touch_raw(false); /* left part-way: the old mapping stays */
}

const os_app_t digitizer_app = {
    .name = "digitizer",
    .title = "Digitizer",
    .start = dg_start,
    .handle = dg_handle,
    .stop = dg_stop,
    .flags = OS_APP_HIDDEN | OS_APP_FULLSCREEN | OS_APP_LOCKED,
};
