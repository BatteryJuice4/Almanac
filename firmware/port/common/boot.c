/*
 * boot.c — from the chip running to the OS running, the same on every chip: the OS's task
 * waits a moment for someone at the console, logs the start, finds the device's parts, then
 * runs the OS. It runs without a display too (the serial-only test mode).
 */
#include "boot.h"

#include <stdio.h>

#include "apps/apps.h"
#include "apps/digitizer/digitizer.h"
#include "apps/welcome/welcome.h"
#include "apps/launcher/launcher.h"
#include "drivers/drv.h"
#include "hal.h"
#include "os/os.h"
#include "os/touchcal.h"
#include "os/words.h"
#include "port.h"

#define TAG "boot"

#ifndef PDA_VERSION
#define PDA_VERSION "dev"
#endif

static void report(void)
{
    /* Give a computer up to 3 s to open the port so the boot log is not lost. */
    port_console_wait(3000);
    printf("\n");
    LOG_I(TAG, "Almanac firmware %s (%s %s), device %s, chip %s, HAL %d", PDA_VERSION, __DATE__,
          __TIME__, PDA_DEVICE_NAME, PORT_NAME, HAL_VERSION);
    if (port_big_size()) {
        LOG_I(TAG, "big memory: %u MB", (unsigned)(port_big_size() >> 20));
    } else {
        LOG_E(TAG, "no big memory (PSRAM): apps and the USB drive are off");
    }
    int missing = drv_start_all();
    if (missing) {
        LOG_W(TAG, "%d part(s) missing; going on without", missing);
    }
}

static void ui_task(void *arg)
{
    (void)arg;
    report();
    words_builtin_install();
    os_init();
    apps_setup();
    port_sem_give(g_boot_os_up); /* the console may look at the card now */
    if (!hal_lcd_present()) {
        LOG_I(TAG, "serial-only test mode: the OS runs without a screen");
    }
    for (;;) {
        const char *resume = os_resume();
        const os_app_t *first = resume ? apps_find(resume) : NULL;
        if (touchcal_needed()) {
            first = &digitizer_app; /* a new panel: calibrate before anything else */
        } else if (!first && welcome_needed() && hal_lcd_present()) {
            first = &welcome_app;
        }
        os_run(first ? first : &launcher_app);
    }
}

port_sem_t g_boot_os_up;

void boot_start(void)
{
    g_boot_os_up = port_sem_new();
    hal_common_init();
    port_task("ui", ui_task, NULL, PORT_UI_STACK_BYTES, PORT_PRIO_NORMAL);
    console_start();
}
