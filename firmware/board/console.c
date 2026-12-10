/*
 * console.c — serial test console over USB CDC (the "serial-only test mode").
 *
 * The task sleeps until stdio reports characters available (no polling).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "hardware/watchdog.h"
#include "pico/bootrom.h"
#include "pico/stdlib.h"

#include "board.h"
#include "apps/ir/ir_code.h"
#include "hal.h"
#include "apps/apps.h"
#include "os/bench.h"
#include "os/evt.h"
#include "radio.h"

#define TAG "con"

static TaskHandle_t s_task;

extern volatile uint32_t g_core_heartbeat[2];

static void chars_available(void *param)
{
    (void)param;
    if (s_task) {
        xTaskNotifyGive(s_task); /* called from the USB task (usb_pico.c) */
    }
}

static void cmd_help(void)
{
    printf("commands:\n"
           "  status          devices, cores, memory, sleep count\n"
           "  sleep <ms>      Pstate sleep (SRAM0 retained), wake on AON timer; Wi-Fi off first\n"
           "  tap <x> <y>     post a pen tap to the UI loop\n"
           "  key <name>      post a button press (power app1..app4 up down left right\n"
           "                  home menu calc find)\n"
           "  app <name>      switch to an app (launcher, settings, gallery, testpattern...)\n"
           "  ls [dir]        list a directory (default /flash)\n"
           "  cat <file>      print a file\n"
           "  sdbench         write and read a 2 MB file on the card; prints KB/s\n"
           "  bench           os/bench.c's rounds a second: the simulator's device profile\n"
           "                  figure (sim/speed.c, docs/speed.md)\n"
           "  irsend <hex>    send a NEC code on the IR LED (e.g. 0x20DF10EF)\n"
           "  wifi on|off|scan|leave|time   radio power (not saved), scan, leave, ask the time\n"
           "  wifi join <ssid> [password]   join (names without spaces); results are logged\n"
           "  bt on [name]|off|scan         Bluetooth power (not saved), look around\n"
           "  bt kbd pair <n>|cancel|forget|log   pair the n-th device of the last scan\n"
           "  bt phone pair on|off|forget|state   let a phone pair (docs/link.md)\n"
           "                  (1 = first; not saved), stop, unpair, print key reports\n"
           "  reboot          watchdog reboot\n"
           "  bootsel         reboot into the USB bootloader (for picotool / UF2)\n");
}

static void cmd_status(void)
{
    const board_dev_t *devs;
    int n = board_probe_results(&devs);
    printf("uptime %llu ms, rtc %lld s\n", (unsigned long long)hal_time_ms(),
           (long long)hal_rtc_get());
    printf("core heartbeats: core0=%lu core1=%lu\n", (unsigned long)g_core_heartbeat[0],
           (unsigned long)g_core_heartbeat[1]);
    printf("FreeRTOS heap free %u bytes (min ever %u), tasks %u\n",
           (unsigned)xPortGetFreeHeapSize(), (unsigned)xPortGetMinimumEverFreeHeapSize(),
           (unsigned)uxTaskGetNumberOfTasks());
    printf("Pstate sleeps since cold boot: %lu, last boot %s\n", (unsigned long)pwr_sleep_count(),
           pwr_woke_from_pstate() ? "was a Pstate wake" : "was a cold boot");
    printf("event queue: %u pending, %u overflows\n", evt_pending(), evt_overflows());
    for (int i = 0; i < n; i++) {
        printf("  %-26s %-15s %s\n", devs[i].name, board_dev_status_name(devs[i].status),
               devs[i].note);
    }
}

static void cmd_ls(const char *path)
{
    int dh = hal_fs_dir_open(path);
    if (dh < 0) {
        printf("cannot open %s (%d)\n", path, dh);
        return;
    }
    hal_fs_entry_t e;
    int n = 0;
    while (hal_fs_dir_read(dh, &e) == 1) {
        if (e.is_dir) {
            printf("  %-40s <dir>\n", e.name);
        } else {
            printf("  %-40s %lu\n", e.name, (unsigned long)e.size);
        }
        n++;
    }
    hal_fs_dir_close(dh);
    printf("%d entr%s\n", n, n == 1 ? "y" : "ies");
}

static void cmd_cat(const char *path)
{
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        printf("cannot open %s (%d)\n", path, fd);
        return;
    }
    char buf[64];
    int n;
    while ((n = hal_fs_read(fd, buf, sizeof(buf))) > 0) {
        fwrite(buf, 1, (size_t)n, stdout);
    }
    hal_fs_close(fd);
    printf("\n");
}

/* Card speed through the whole file stack (FatFs writes whole clusters as multi-block). */
static void cmd_sdbench(void)
{
    static uint8_t buf[4096];
    const char *path = "/sd/PDA/bench.tmp";
    const int chunks = 512; /* 2 MB */
    for (size_t i = 0; i < sizeof(buf); i++) {
        buf[i] = (uint8_t)(i * 7);
    }
    hal_fs_mkdir("/sd/PDA");
    int fd = hal_fs_open(path, HAL_FS_WRITE);
    if (fd < 0) {
        printf("cannot write %s (%d)\n", path, fd);
        return;
    }
    uint64_t t0 = hal_time_ms();
    int rc = 0;
    for (int i = 0; i < chunks && rc >= 0; i++) {
        rc = hal_fs_write(fd, buf, sizeof(buf));
    }
    int rc_close = hal_fs_close(fd);
    uint64_t t1 = hal_time_ms();
    if (rc < 0 || rc_close < 0) {
        printf("write failed (%d, %d)\n", rc, rc_close);
        hal_fs_remove(path);
        return;
    }
    fd = hal_fs_open(path, HAL_FS_READ);
    for (int i = 0; i < chunks && fd >= 0 && hal_fs_read(fd, buf, sizeof(buf)) > 0; i++) {
    }
    hal_fs_close(fd);
    uint64_t t2 = hal_time_ms();
    hal_fs_remove(path);
    unsigned kb = chunks * sizeof(buf) / 1024;
    printf("write %u KB in %llu ms (%llu KB/s), read in %llu ms (%llu KB/s)\n", kb,
           (unsigned long long)(t1 - t0), (unsigned long long)(kb * 1000ull / (t1 - t0 + 1)),
           (unsigned long long)(t2 - t1), (unsigned long long)(kb * 1000ull / (t2 - t1 + 1)));
}

/* The fixed workload of os/bench.h, timed: its rounds a second go into the simulator's
 * device profiles (sim/speed.c), replacing the estimate there. */
static void cmd_bench(void)
{
    volatile uint32_t sink = 0;
    uint32_t rounds = 500;
    uint64_t t0 = hal_time_ms();
    sink += bench_int(rounds);
    uint64_t t1 = hal_time_ms();
    uint32_t frounds = 2000;
    sink += bench_float(frounds);
    uint64_t t2 = hal_time_ms();
    printf("bench: int %llu rounds/s (checksum %lu for 10), float %llu rounds/s\n",
           (unsigned long long)(rounds * 1000ull / (t1 - t0 + 1)), (unsigned long)bench_int(10),
           (unsigned long long)(frounds * 1000ull / (t2 - t1 + 1)));
    (void)sink;
}

/* Wi-Fi bring-up without a display: the driver logs every result. */
static void cmd_wifi(int argc, char **argv)
{
    static const char *const states[] = {"off",      "starting",   "ready",
                                         "scanning", "connecting", "connected"};
    const char *sub = argv[1];
    if (!strcmp(sub, "on")) {
        hal_wifi_on();
    } else if (!strcmp(sub, "off")) {
        hal_wifi_off();
    } else if (!strcmp(sub, "scan")) {
        hal_wifi_scan();
    } else if (!strcmp(sub, "leave")) {
        hal_wifi_disconnect();
    } else if (!strcmp(sub, "time")) {
        hal_wifi_get_time();
    } else if (!strcmp(sub, "join") && argc >= 3) {
        hal_wifi_connect(argv[2], argc > 3 ? argv[3] : "");
    } else {
        printf("usage: wifi on|off|scan|leave|time, wifi join <ssid> [password]\n");
        return;
    }
    int st = hal_wifi_state();
    printf("wifi: queued (now %s)\n", st >= 0 && st <= HAL_WIFI_CONNECTED ? states[st] : "?");
}

/* Bluetooth bring-up without a display: the driver logs every result. */
static void cmd_bt(int argc, char **argv)
{
    const char *sub = argv[1];
    if (!strcmp(sub, "on")) {
        hal_bt_on(argc > 2 ? argv[2] : "Almanac");
    } else if (!strcmp(sub, "off")) {
        hal_bt_off();
    } else if (!strcmp(sub, "scan")) {
        hal_bt_scan(false);
    } else if (!strcmp(sub, "kbd") && argc >= 3) {
        if (!strcmp(argv[2], "pair") && argc == 4) {
            static hal_bt_dev_t devs[HAL_BT_SCAN_MAX];
            int n = hal_bt_devices(devs, HAL_BT_SCAN_MAX), i = atoi(argv[3]) - 1;
            if (i < 0 || i >= n) {
                printf("bt kbd pair: the last scan found %d device(s)\n", n);
                return;
            }
            hal_bt_kbd_pair(&devs[i]); /* the passkey and the result are logged */
        } else if (!strcmp(argv[2], "cancel")) {
            hal_bt_kbd_cancel();
        } else if (!strcmp(argv[2], "forget")) {
            hal_bt_kbd_forget();
        } else if (!strcmp(argv[2], "log")) {
            printf("key reports: %s\n", bt_pico_toggle_report_log() ? "printed" : "quiet");
            return;
        } else {
            printf("usage: bt kbd pair <n>|cancel|forget|log\n");
            return;
        }
        printf("bt kbd: queued (keyboard state %d)\n", hal_bt_kbd_state());
        return;
    } else if (!strcmp(sub, "phone") && argc >= 3) {
        /* Without a screen: the Pair Phone dialog's pairing mode, by hand. The pairing
         * lasts until a restart (Settings > Bluetooth is what saves it). */
        if (!strcmp(argv[2], "pair") && argc == 4) {
            hal_bt_phone_pair(!strcmp(argv[3], "on")); /* the passkey is logged */
        } else if (!strcmp(argv[2], "forget")) {
            hal_bt_phone_forget();
        } else if (strcmp(argv[2], "state") != 0) {
            printf("usage: bt phone pair on|off|forget|state\n");
            return;
        }
        printf("bt phone: %s\n",
               hal_bt_phone_state() == HAL_BT_PHONE_CONNECTED ? "connected" : "not connected");
        return;
    } else {
        printf("usage: bt on [name]|off|scan|kbd ...|phone ...\n");
        return;
    }
    printf("bt: queued (now state %d)\n", hal_bt_state());
}

static void run_command(char *line)
{
    char *argv[4] = {0};
    int argc = 0;
    for (char *t = strtok(line, " \t"); t && argc < 4; t = strtok(NULL, " \t")) {
        argv[argc++] = t;
    }
    if (argc == 0) {
        return;
    }
    if (!strcmp(argv[0], "help") || !strcmp(argv[0], "?")) {
        cmd_help();
    } else if (!strcmp(argv[0], "status")) {
        cmd_status();
    } else if (!strcmp(argv[0], "bench")) {
        cmd_bench();
    } else if (!strcmp(argv[0], "sleep") && argc == 2) {
        int rc = pwr_pstate_sleep_ms((uint32_t)strtoul(argv[1], NULL, 0));
        printf("sleep failed: %d\n", rc);
    } else if (!strcmp(argv[0], "tap") && argc == 3) {
        int x = atoi(argv[1]), y = atoi(argv[2]);
        evt_post_pen(EVT_PEN_DOWN, x, y);
        evt_post_pen(EVT_PEN_UP, x, y);
        printf("posted tap %d,%d\n", x, y);
    } else if (!strcmp(argv[0], "key") && argc == 2) {
        evt_key_t k = evt_key_from_name(argv[1]);
        if (k == KEY_NONE) {
            printf("unknown key '%s'\n", argv[1]);
        } else {
            evt_post_key(EVT_KEY_DOWN, k);
            evt_post_key(EVT_KEY_UP, k);
            printf("posted key %s\n", evt_key_name(k));
        }
    } else if (!strcmp(argv[0], "app") && argc == 2) {
        const os_app_t *app = apps_find(argv[1]);
        if (!app) {
            printf("unknown app '%s'\n", argv[1]);
        } else {
            os_switch_app(app);
            printf("switching to %s\n", app->name);
        }
    } else if (!strcmp(argv[0], "ls")) {
        cmd_ls(argc > 1 ? argv[1] : "/flash");
    } else if (!strcmp(argv[0], "irsend") && argc == 2) {
        static hal_ir_code_t code;
        ir_nec_encode((uint32_t)strtoul(argv[1], NULL, 16), &code);
        printf(hal_ir_send(&code) ? "sent\n" : "IR busy or unavailable\n");
    } else if (!strcmp(argv[0], "wifi") && argc >= 2) {
        cmd_wifi(argc, argv);
    } else if (!strcmp(argv[0], "bt") && argc >= 2) {
        cmd_bt(argc, argv);
    } else if (!strcmp(argv[0], "sdbench")) {
        cmd_sdbench();
    } else if (!strcmp(argv[0], "cat") && argc == 2) {
        cmd_cat(argv[1]);
    } else if (!strcmp(argv[0], "reboot")) {
        printf("rebooting\n");
        stdio_flush();
        vTaskDelay(pdMS_TO_TICKS(50));
        watchdog_reboot(0, 0, 10);
    } else if (!strcmp(argv[0], "bootsel")) {
        printf("rebooting to BOOTSEL\n");
        stdio_flush();
        vTaskDelay(pdMS_TO_TICKS(50));
        reset_usb_boot(0, 0);
    } else {
        printf("unknown command; type 'help'\n");
    }
}

static void console_task(void *param)
{
    (void)param;
    static char line[96];
    size_t len = 0;

    stdio_set_chars_available_callback(chars_available, NULL);
    printf("serial test console ready; type 'help'\n> ");

    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        int c;
        while ((c = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
            if (c == '\r' || c == '\n') {
                if (len == 0 && c == '\n') {
                    continue; /* swallow the LF of a CRLF */
                }
                putchar('\n');
                line[len] = '\0';
                run_command(line);
                len = 0;
                printf("> ");
            } else if ((c == 0x7F || c == '\b') && len > 0) {
                len--;
                printf("\b \b");
            } else if (c >= ' ' && c < 0x7F && len < sizeof(line) - 1) {
                line[len++] = (char)c;
                putchar(c);
            }
        }
        stdio_flush();
    }
}

void console_start(void)
{
    /* Core 0: stdio/USB (and therefore Pstate entry) belong to the core that ran
     * stdio_init_all(). */
    xTaskCreate(console_task, "console", 1024, NULL, tskIDLE_PRIORITY + 1, &s_task);
    vTaskCoreAffinitySet(s_task, 1u << 0);
}
