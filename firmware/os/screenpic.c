/* screenpic.c — see screenpic.h. */
#include "os/screenpic.h"

#include <stdio.h>

#include "hal.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/png_write.h"
#include "os/tz.h"
#include "ui/fb.h"
#include "ui/form.h"

#define TAG "screenpic"
#define DIR "/sd/PDA/photos"

static bool s_secret;
static int s_prompts;

void screenpic_secret(void)
{
    s_secret = true;
}

void screenpic_prompt(int delta)
{
    s_prompts += delta;
}

void screenpic_app_started(void)
{
    s_secret = false;
}

static void row_of(void *ctx, int y, uint8_t *row)
{
    (void)ctx;
    for (int x = 0; x < ui_fb_width(); x++) {
        row[x] = (uint8_t)ui_fb_get_pixel(x, y);
    }
}

/* The screen in reverse and back: nothing is drawn over what was there. */
static void blink(void)
{
    ui_rect_t clip = ui_fb_get_clip();
    ui_fb_set_clip(NULL);
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < ui_fb_height(); y++) {
            for (int x = 0; x < ui_fb_width(); x++) {
                ui_fb_set_pixel(x, y, (ui_color_t)(7 - ui_fb_get_pixel(x, y)));
            }
        }
        ui_fb_flush();
    }
    ui_fb_set_clip(&clip);
}

void screenpic_take(void)
{
    if (s_secret || s_prompts > 0) {
        ui_alert(UI_ALERT_INFO, "Screen Picture",
                 s_prompts > 0 ? "Not while a password is asked for."
                               : "Not while private records may be showing. Close this app first, "
                                 "or hide them in Security.",
                 "OK");
        return;
    }
    if (!hal_fs_mounted("/sd")) {
        ui_alert(UI_ALERT_INFO, "Screen Picture", "Insert the memory card first.", "OK");
        return;
    }
    static uint8_t row[HAL_LCD_MAX_WIDTH];
    uint8_t pal[8 * 3];
    for (int i = 0; i < 8; i++) {
        uint32_t rgb = ui_color_rgb((ui_color_t)i);
        pal[3 * i] = (uint8_t)(rgb >> 16);
        pal[3 * i + 1] = (uint8_t)(rgb >> 8);
        pal[3 * i + 2] = (uint8_t)rgb;
    }
    dt_t t;
    dt_from_secs(tz_now(), &t);
    char path[HAL_FS_PATH_MAX], nth[8] = "";
    fs_mkdirs(DIR);
    for (int i = 2;; i++) {
        snprintf(path, sizeof(path), DIR "/%04d-%02d-%02d_%02d%02d%02d%s.png", t.year, t.month, t.day,
                 t.hour, t.min, t.sec, nth);
        if (!fs_exists(path) || i > 99) {
            break;
        }
        snprintf(nth, sizeof(nth), "-%d", i);
    }
    int rc = png_write_indexed(path, ui_fb_width(), ui_fb_height(), pal, 8, NULL, 0, row_of, NULL, row);
    if (rc < 0) {
        LOG_W(TAG, "not saved (%d)", rc);
        ui_alert(UI_ALERT_ERROR, "Screen Picture",
                 rc == HAL_FS_ENOSPC ? "The card is full." : "The picture could not be saved.", "OK");
        return;
    }
    LOG_I(TAG, "%s", path);
    blink();
}
