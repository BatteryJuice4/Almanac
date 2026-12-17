/*
 * console_rp2350.c — the port's side of the serial console (hal/port.h): characters from the
 * SDK's stdio (usb.c's driver), restarting, and the RP2350's own commands.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "hardware/watchdog.h"
#include "boot/picoboot_constants.h" /* REBOOT2_FLAG_*: an update's restart */
#include "pico/bootrom.h"
#include "pico/stdlib.h"
#include "port.h"
#include "rp2350.h"
#include "task.h"
#if PDA_HAS_BT
#include "radio.h"
#endif

static port_sem_t s_chars;

static void chars_available(void *param)
{
    (void)param;
    port_sem_give(s_chars); /* from the USB task (usb.c) */
}

int port_getchar(void)
{
    if (!s_chars) {
        s_chars = port_sem_new();
        pstate_report();
        stdio_set_chars_available_callback(chars_available, NULL);
    }
    for (;;) {
        int c = getchar_timeout_us(0);
        if (c != PICO_ERROR_TIMEOUT) {
            return c;
        }
        stdio_flush();
        port_sem_take(s_chars, PORT_FOREVER);
    }
}

#if !PDA_HAS_USB
bool port_console_wait(unsigned ms)
{
    (void)ms;
    return true; /* on a UART nobody can tell */
}
#endif

static void settle(void)
{
    stdio_flush();
    port_sleep_ms(50);
}

void port_restart(void)
{
    settle();
    watchdog_reboot(0, 0, 10);
}

void port_fw_start(void)
{
    uint32_t at = fwslot_start_address();
    if (!at) {
        return;
    }
    settle();
    /* Its first start: the boot ROM's watchdog runs until it calls port_fw_keep() (fwslot.c) */
    rom_reboot(REBOOT2_FLAG_REBOOT_TYPE_FLASH_UPDATE, 100, at, 0);
    for (;;) {
        port_sleep_ms(1000);
    }
}

void port_bootloader(void)
{
    settle();
    reset_usb_boot(0, 0);
}

void port_status(void)
{
    printf("core heartbeats: core0=%lu core1=%lu\n", (unsigned long)g_core_heartbeat[0],
           (unsigned long)g_core_heartbeat[1]);
    printf("FreeRTOS heap free %u bytes (min ever %u), tasks %u\n",
           (unsigned)xPortGetFreeHeapSize(), (unsigned)xPortGetMinimumEverFreeHeapSize(),
           (unsigned)uxTaskGetNumberOfTasks());
    pstate_status();
}

void port_help(void)
{
    printf("RP2350 only:\n"
           "  sleep <ms>      Pstate sleep (SRAM0 retained), wake on the AON timer\n");
#if PDA_HAS_BT
    printf("  keylog          print a Bluetooth keyboard's reports, or stop\n");
#endif
}

bool port_command(int argc, char **argv)
{
    if (!strcmp(argv[0], "sleep") && argc == 2) {
        int rc = pstate_sleep_ms((uint32_t)strtoul(argv[1], NULL, 0));
        printf("sleep failed: %d\n", rc);
        return true;
    }
#if PDA_HAS_BT
    if (!strcmp(argv[0], "keylog")) {
        printf("key reports: %s\n", bt_pico_toggle_report_log() ? "printed" : "quiet");
        return true;
    }
#endif
    return false;
}
