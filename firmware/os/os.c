#include "os/os.h"

#include "hal.h"
#include "ui/fb.h"

#define TAG "os"

void os_init(void)
{
    evt_init();
    ui_fb_init();
    if (!hal_lcd_init()) {
        LOG_W(TAG, "display not present; running without screen");
    }
    hal_lcd_set_mode(ui_color_mode() ? HAL_LCD_MODE_COLOR : HAL_LCD_MODE_MONO);
}

void os_run(const os_app_t *app)
{
    LOG_I(TAG, "starting app '%s'", app->name);
    if (app->start) {
        app->start();
    }
    ui_fb_flush();

    for (;;) {
        evt_t e;
        evt_get(&e, -1);
        if (e.type == EVT_PEN_DOWN || e.type == EVT_PEN_UP) {
            LOG_D(TAG, "%s %d,%d", evt_type_name(e.type), e.pen.x, e.pen.y);
        } else if (e.type == EVT_KEY_DOWN || e.type == EVT_KEY_UP) {
            LOG_D(TAG, "%s %s", evt_type_name(e.type), evt_key_name(e.key.code));
        }
        if (app->handle) {
            app->handle(&e);
        }
        ui_fb_flush();
        if (e.type == EVT_APP_STOP) {
            break;
        }
    }

    if (app->stop) {
        app->stop();
    }
    ui_fb_flush();
    LOG_I(TAG, "app '%s' stopped", app->name);
}
