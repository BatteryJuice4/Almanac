#include "os/os.h"

#include <stddef.h>

#include "hal.h"
#include "ui/fb.h"

#define TAG "os"

static const os_app_t *s_current;
static const os_app_t *s_next;
static const os_app_t *s_home;
static volatile bool s_quit;
static uint64_t s_deadline; /* hal_time_ms() for the next EVT_NIL, 0 = none */
static volatile bool s_stop_posted; /* one EVT_APP_STOP per app, however many requests */

static void request_stop(void)
{
    if (!s_stop_posted) {
        s_stop_posted = true;
        evt_post_simple(EVT_APP_STOP);
    }
}

void os_init(void)
{
    evt_init();
    ui_fb_init();
    if (!hal_lcd_init()) {
        LOG_W(TAG, "display not present; running without screen");
    }
    hal_lcd_set_mode(ui_color_mode() ? HAL_LCD_MODE_COLOR : HAL_LCD_MODE_MONO);
}

void os_set_home(const os_app_t *home)
{
    s_home = home;
}

const os_app_t *os_home(void)
{
    return s_home;
}

void os_set_timeout(int32_t ms)
{
    s_deadline = ms < 0 ? 0 : hal_time_ms() + (uint64_t)ms;
}

/* Timeout for the next evt_get(): time left until the deadline, or forever. */
static int32_t next_timeout(void)
{
    if (!s_deadline) {
        return -1;
    }
    uint64_t now = hal_time_ms();
    return now >= s_deadline ? 0 : (int32_t)(s_deadline - now);
}

const os_app_t *os_current_app(void)
{
    return s_current;
}

void os_switch_app(const os_app_t *app)
{
    if (!app) {
        return;
    }
    s_next = app;
    request_stop();
}

void os_quit(void)
{
    s_quit = true;
    request_stop();
}

bool os_sys_handle(const evt_t *e)
{
    if (e->type == EVT_KEY_DOWN && e->key.code == KEY_HOME) {
        if (s_home && s_current != s_home) {
            os_switch_app(s_home);
        }
        return true;
    }
    return false;
}

static void log_event(const evt_t *e)
{
    if (e->type == EVT_PEN_DOWN || e->type == EVT_PEN_UP) {
        LOG_D(TAG, "%s %d,%d", evt_type_name(e->type), e->pen.x, e->pen.y);
    } else if (e->type == EVT_KEY_DOWN || e->type == EVT_KEY_UP) {
        LOG_D(TAG, "%s %s", evt_type_name(e->type), evt_key_name(e->key.code));
    } else if (e->type >= EVT_CTL_SELECT && e->type <= EVT_MENU) {
        LOG_D(TAG, "%s id=%u value=%d col=%d", evt_type_name(e->type), e->ctl.id, e->ctl.value,
              e->ctl.col);
    }
}

/* Runs one app until it is told to stop. */
static void run_app(const os_app_t *app)
{
    s_current = app;
    s_deadline = 0;
    LOG_I(TAG, "starting app '%s'", app->name);
    if (app->start) {
        app->start();
    }
    ui_fb_flush();

    for (;;) {
        evt_t e;
        evt_get(&e, next_timeout());
        if (e.type == EVT_NIL) {
            if (s_deadline && hal_time_ms() < s_deadline) {
                continue; /* woke early with nothing to do */
            }
            s_deadline = 0; /* one-shot */
        }
        log_event(&e);
        if (os_sys_handle(&e)) {
            ui_fb_flush();
            continue;
        }
        if (app->handle) {
            app->handle(&e);
        }
        ui_fb_flush();
        if (e.type == EVT_APP_STOP) {
            s_stop_posted = false;
            break;
        }
    }

    if (app->stop) {
        app->stop();
    }
    ui_fb_flush();
    LOG_I(TAG, "app '%s' stopped", app->name);
    s_current = NULL;
}

void os_run(const os_app_t *first)
{
    const os_app_t *app = first;
    s_quit = false;
    while (app) {
        s_next = NULL;
        run_app(app);
        if (s_quit) {
            break;
        }
        if (s_next) {
            app = s_next;
        } else {
            app = (s_home && app != s_home) ? s_home : NULL;
        }
    }
    /* Drop stale stop requests so a later os_run() starts clean. */
    evt_t e;
    while (evt_poll(&e)) {
    }
}
