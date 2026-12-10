/*
 * main.c — firmware entry point (RP2350B: Pimoroni Pico Plus 2 W, later Rev 1).
 *
 * Boot order: HAL + stdio, then FreeRTOS tasks; the UI task first waits briefly for a
 * serial terminal, logs the boot (Pstate wake check, device probe), then runs the OS:
 *   usb       core 0   TinyUSB: serial console, /data drive, reset interface (usb_pico.c)
 *   ui        core 0   the shared OS event loop (os/), runs even without a display
 *   hb0/hb1   core 0/1 heartbeats proving both cores schedule FreeRTOS tasks
 *   console   core 0   serial test console (status, Pstate sleep, ...)
 */
#include <stdio.h>

#include "FreeRTOS.h"
#include "task.h"

#include "pico/stdlib.h"

#include "apps/apps.h"
#include "apps/digitizer/digitizer.h"
#include "apps/launcher/launcher.h"
#include "board.h"
#include "hal.h"
#include "os/words.h"
#include "os/os.h"
#include "os/touchcal.h"

/* The UI task also runs Lua apps. Their worst case (55 nested C calls, see
 * lua/lua_user.h) needs ~45 KB on the Cortex-M33; the rest is for the OS and dialogs. */
#define UI_STACK_WORDS (56 * 1024 / 4)

#define TAG "main"

#ifndef PDA_VERSION
#define PDA_VERSION "dev"
#endif

#define HEARTBEAT_LOG_MS 30000

volatile uint32_t g_core_heartbeat[2];

static void heartbeat_task(void *param)
{
    uint32_t want_core = (uint32_t)(uintptr_t)param;
    uint32_t core = get_core_num();
    LOG_I(TAG, "heartbeat task running on core %lu%s", (unsigned long)core,
          core == want_core ? "" : " (WRONG CORE)");
    TickType_t last = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&last, pdMS_TO_TICKS(1000));
        g_core_heartbeat[get_core_num()]++;
        if ((g_core_heartbeat[want_core] % (HEARTBEAT_LOG_MS / 1000)) == 0) {
            LOG_I(TAG, "core %lu alive (%lu s)", (unsigned long)get_core_num(),
                  (unsigned long)g_core_heartbeat[want_core]);
        }
    }
}

static void boot_report(void)
{
    /* Give a computer up to 3 s to open the port so the boot log is not lost. */
    usb_pico_wait_terminal(3000);
    printf("\n");
    LOG_I(TAG, "Almanac firmware %s (%s %s), board %s", PDA_VERSION, __DATE__, __TIME__,
          PICO_BOARD);
    pwr_report_boot();
    int failed = pwr_take_failed_attempt();
    if (failed) {
        LOG_E(TAG, "previous Pstate attempt failed with error %d", failed);
    }
    int missing = board_probe_all();
    if (missing) {
        LOG_W(TAG, "%d device(s) missing; continuing in serial-only test mode", missing);
    }
}

static void ui_task(void *param)
{
    (void)param;
    hal_pico_set_ui_task(xTaskGetCurrentTaskHandle());
    boot_report();
    words_builtin_install();
    os_init();
    apps_setup();
    if (!hal_lcd_present()) {
        LOG_I(TAG, "serial-only test mode: UI loop runs without a screen");
    }
    for (;;) {
        const char *resume = os_resume();
        const os_app_t *first = resume ? apps_find(resume) : NULL;
        if (touchcal_needed()) {
            first = &digitizer_app; /* a new panel: calibrate before anything else */
        }
        os_run(first ? first : &launcher_app);
    }
}

int main(void)
{
    hal_pico_init();
    stdio_init_all();
    pwr_init();

    usb_pico_start();
    wifi_pico_start();
    TaskHandle_t t;
    xTaskCreate(ui_task, "ui", UI_STACK_WORDS, NULL, tskIDLE_PRIORITY + 2, &t);
    vTaskCoreAffinitySet(t, 1u << 0);
    xTaskCreate(heartbeat_task, "hb0", 512, (void *)0, tskIDLE_PRIORITY + 1, &t);
    vTaskCoreAffinitySet(t, 1u << 0);
    xTaskCreate(heartbeat_task, "hb1", 512, (void *)1, tskIDLE_PRIORITY + 1, &t);
    vTaskCoreAffinitySet(t, 1u << 1);
    console_start();

    vTaskStartScheduler();
    LOG_E(TAG, "scheduler exited");
    for (;;) {
        __wfi();
    }
}

/* ---- FreeRTOS hooks -------------------------------------------------------------------- */

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    printf("FATAL: stack overflow in task %s\n", name);
    panic("stack overflow");
}

void vApplicationMallocFailedHook(void)
{
    panic("FreeRTOS malloc failed");
}
