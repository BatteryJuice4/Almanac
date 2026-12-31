/*
 * console.c — the serial console (the "serial-only test mode"), the same on every chip. The
 * task sleeps until a character comes (port_getchar). What only one chip can do (Pstate
 * sleep...) is its port's own: port_status, port_help, port_command (hal/port.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/apps.h"
#include "apps/ir/ir_code.h"
#include "boot.h"
#include "bringup.h"
#include "drivers/drv.h"
#include "hal.h"
#include "os/bench.h"
#include "os/evt.h"
#include "os/portcheck.h"
#include "os/sounds.h"
#include "pda.h"
#include "port.h"

/* Each task's stack and the most of it used so far (its high-water mark). Run it after using the
 * device a while (reading aloud, a Lua app, a sync): a task with little left is where a stack
 * overflow would come from. tools/stackuse.py gives the worst case the code could reach. */
static void cmd_stacks(void)
{
    port_stack_t st[16];
    int n = port_task_stacks(st, 16);
    if (n == 0) {
        printf("stacks: this port can't tell\n");
        return;
    }
    printf("%-16s %8s %9s %8s\n", "task", "size", "most used", "left");
    for (int i = 0; i < n; i++) {
        unsigned used = st[i].stack_bytes > st[i].free_min ? st[i].stack_bytes - st[i].free_min : 0;
        printf("%-16s %8u %9u %8u%s\n", st[i].name, st[i].stack_bytes, used, st[i].free_min,
               st[i].free_min < 1024 ? "  LOW" : "");
    }
}

static void cmd_help(void)
{
    printf("commands:\n"
           "  status          the device's parts, memory\n"
           "  check           the port check: does this device do what the OS needs?\n"
           "                  (docs/porting.md; also in the Hardware Test app)\n"
           "  bringup [parts|power|all] [seconds] [sleep]\n"
           "                  each part, then each power state held for the seconds\n"
           "                  (10); sleep: end in Pstate. For tools/bringup.py (docs/bringup.md)\n"
           "  tap <x> <y>     post a pen tap to the UI loop\n"
           "  key <name>      post a button press (power app1..app4 up down left right\n"
           "                  home menu calc find)\n"
           "  app <name>      switch to an app (launcher, settings, hwtest, gallery...)\n"
           "  ls [dir]        list a directory (default /flash)\n"
           "  cat <file>      print a file\n"
           "  sdbench         write and read a 2 MB file on the card; prints KB/s\n"
           "  stacks          each task's stack: its size and the most it has used\n"
           "                  (tools/stackuse.py gives the worst case the code can reach)\n"
           "  bench           os/bench.c's rounds a second: the simulator's device profile\n"
           "                  figure (sim/speed.c, docs/speed.md)\n"
           "  irsend <hex>    send a NEC code on the IR LED (e.g. 0x20DF10EF)\n"
           "  wifi on|off|scan|leave|time   radio power (not saved), scan, leave, ask the time\n"
           "  wifi join <ssid> [password]   join (names without spaces); results are logged\n"
           "  bt on [name]|off|scan         Bluetooth power (not saved), look around\n"
           "  bt kbd pair <n>|cancel|forget   pair the n-th device of the last scan\n"
           "                  (1 = first; not saved), stop, unpair\n"
           "  bt phone pair on|off|forget|state   let a phone pair (docs/link.md)\n"
           "  sound alarm|message|key|off   the buzzer and the vibration motor\n"
           "  reboot          restart\n"
           "  bootsel         restart into the bootloader, for new firmware\n");
    port_help();
}

static void cmd_status(void)
{
    printf("device %s, chip %s, uptime %llu ms, rtc %lld s\n", PDA_DEVICE_NAME, PORT_NAME,
           (unsigned long long)hal_time_ms(), (long long)hal_rtc_get());
    printf("big memory: %u MB\n", (unsigned)(port_big_size() >> 20));
    port_status();
    printf("event queue: %u pending, %u overflows\n", evt_pending(), evt_overflows());
    drv_state_t st;
    const char *note, *name;
    for (int i = 0; (name = drv_info(i, &st, &note)) != NULL; i++) {
        printf("  %-26s %-15s %s\n", name, drv_state_name(st), note);
    }
}

static void check_line(void *ctx, const portcheck_line_t *l)
{
    (void)ctx;
    printf("  %-6s %-12s %s\n", portcheck_verdict(l->verdict), l->what, l->detail);
}

/* In this task, beside the running OS: every call it makes may come from any task. */
static void cmd_check(void)
{
    portcheck_sum_t sum;
    portcheck_run(check_line, NULL, &sum);
    printf("%d ok, %d not here, %d failed\n", sum.ok, sum.absent, sum.failed);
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
        } else {
            printf("usage: bt kbd pair <n>|cancel|forget\n");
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
    } else if (!strcmp(argv[0], "stacks")) {
        cmd_stacks();
    } else if (!strcmp(argv[0], "bench")) {
        cmd_bench();
    } else if (!strcmp(argv[0], "check")) {
        cmd_check();
    } else if (!strcmp(argv[0], "bringup")) {
        bringup_what_t what = BRINGUP_ALL;
        int hold_s = 10;
        bool sleep = false;
        for (int i = 1; i < argc; i++) {
            if (!strcmp(argv[i], "parts")) {
                what = BRINGUP_PARTS;
            } else if (!strcmp(argv[i], "power")) {
                what = BRINGUP_POWER;
            } else if (!strcmp(argv[i], "sleep")) {
                sleep = true;
            } else if (strcmp(argv[i], "all")) {
                hold_s = atoi(argv[i]);
            }
        }
        bringup_run(what, hold_s, sleep);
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
    } else if (!strcmp(argv[0], "sound") && argc == 2) {
        snd_try(!strcmp(argv[1], "alarm")     ? PDA_SOUND_ALARM
                : !strcmp(argv[1], "message") ? PDA_SOUND_MESSAGE
                : !strcmp(argv[1], "key")     ? PDA_SOUND_KEY
                                              : PDA_SOUND_NONE);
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
        port_restart();
    } else if (!strcmp(argv[0], "bootsel")) {
        printf("restarting into the bootloader\n");
        port_bootloader();
    } else if (!port_command(argc, argv)) {
        printf("unknown command; type 'help'\n");
    }
}

static void console_task(void *param)
{
    (void)param;
    static char line[96];
    size_t len = 0;

    /* a bring-up run from the card, once the OS is up (docs/bringup.md, "No USB at all") */
    if (port_sem_take(g_boot_os_up, 30000) && bringup_from_card()) {
        printf("bring-up from the card finished; log in /sd/PDA/bringup/log.txt\n");
    }
    printf("serial console ready; type 'help'\n> ");
    for (;;) {
        fflush(stdout);
        int c = port_getchar();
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
}

void console_start(void)
{
    port_task("console", console_task, NULL, 6144, PORT_PRIO_LOW);
}
