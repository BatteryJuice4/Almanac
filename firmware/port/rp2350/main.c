/*
 * main.c — the RP2350's entry point.
 *
 * Boot order: the chip layer and stdio, then the tasks:
 *   usb       core 0   TinyUSB: serial console, the card as a drive, reset interface (usb.c)
 *   ui        core 0   the OS (port/common/boot.c), also without a display
 *   hb0/hb1   core 0/1 heartbeats proving both cores schedule FreeRTOS tasks
 *   console   core 0   the serial console (port/common/console.c)
 *   wifi      core 1   the radio, if the device has one (radio_wifi.c)
 */
#include <stdio.h>

#include "FreeRTOS.h"
#include "boot.h"
#include "hal.h"
#include "pico/stdlib.h"
#include "rp2350.h"
#include "task.h"

#define TAG "main"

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

int main(void)
{
    rp2350_port_init();
    stdio_init_all();
    pstate_init();

#if PDA_HAS_USB
    usb_start();
#endif
#if PDA_HAS_WIFI
    wifi_pico_start();
#endif
    boot_start();
    TaskHandle_t t;
    xTaskCreate(heartbeat_task, "hb0", 512, (void *)0, tskIDLE_PRIORITY + 1, &t);
    vTaskCoreAffinitySet(t, 1u << 0);
    xTaskCreate(heartbeat_task, "hb1", 512, (void *)1, tskIDLE_PRIORITY + 1, &t);
    vTaskCoreAffinitySet(t, 1u << 1);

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
