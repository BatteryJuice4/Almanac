/*
 * bringup.c — the console's `bringup` (bringup.h, docs/bringup.md): every part, the port
 * check, a few tests that make the parts do something, then the power states one after
 * another. Runs in the console's task beside the OS, through hal.h and port.h only, so it is
 * the same on every chip (tests/port/test_port.c runs it on the PC's simulated board).
 *
 * What needs a person (the picture, taps landing, keys) stays Hardware Test's; here a person
 * only listens (the buzzer), feels (the motor) and watches the light ramp, and says what
 * they saw if something looks wrong. Untested on hardware.
 */
#include "bringup.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "drivers/drv.h"
#include "hal.h"
#include "os/os.h"
#include "os/portcheck.h"
#include "pda.h"
#include "port.h"

#define CARD_TMP   "/sd/PDA/bringup.tmp"
#define CARD_BYTES (64 * 1024)
#define CARD_CHUNK 4096

static portcheck_sum_t s_sum;
/* In big memory (PSRAM), not SRAM: a bench tool's buffers. One command runs at a time. */
static uint8_t PORT_BIG("bringup") s_buf[CARD_CHUNK];
static hal_wifi_net_t PORT_BIG("bringup_nets") s_nets[HAL_WIFI_SCAN_MAX];

static bool has(int feat)
{
    return (hal_features() & HAL_FEAT(feat)) != 0;
}

static void test_line(portcheck_verdict_t v, const char *what, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
static void test_line(portcheck_verdict_t v, const char *what, const char *fmt, ...)
{
    char detail[120];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(detail, sizeof(detail), fmt, ap);
    va_end(ap);
    printf("@test %s|%s|%s\n", what, portcheck_verdict(v), detail);
    fflush(stdout);
    if (v == PORTCHECK_OK) {
        s_sum.ok++;
    } else if (v == PORTCHECK_ABSENT) {
        s_sum.absent++;
    } else {
        s_sum.failed++;
    }
}

static void check_line(void *ctx, const portcheck_line_t *l)
{
    (void)ctx;
    printf("@check %s|%s|%s\n", l->what, portcheck_verdict(l->verdict), l->detail);
    fflush(stdout);
}

/* ---- The tests ------------------------------------------------------------------------- */

static void test_light(void)
{
    if (!has(PDA_FEAT_LIGHT)) {
        test_line(PORTCHECK_ABSENT, "light", "no screen light");
        return;
    }
    /* up and down again in two seconds: watch the corners for an uneven or flickering LED */
    for (int pct = 0; pct <= 100; pct += 10) {
        hal_light_set(pct);
        port_sleep_ms(100);
    }
    for (int pct = 100; pct >= 0; pct -= 10) {
        hal_light_set(pct);
        port_sleep_ms(100);
    }
    hal_light_set(0);
    test_line(PORTCHECK_OK, "light", "ramped 0-100-0 %%; left off");
}

static void test_sound(void)
{
    if (has(PDA_FEAT_SOUND)) {
        hal_buzzer(2000);
        port_sleep_ms(300);
        hal_buzzer(0);
        test_line(PORTCHECK_OK, "buzzer", "2 kHz for 0.3 s (heard?)");
    } else {
        test_line(PORTCHECK_ABSENT, "buzzer", "no buzzer");
    }
    if (has(PDA_FEAT_VIBRATE)) {
        hal_vibrate(true);
        port_sleep_ms(300);
        hal_vibrate(false);
        test_line(PORTCHECK_OK, "vibrate", "on for 0.3 s (felt?)");
    } else {
        test_line(PORTCHECK_ABSENT, "vibrate", "no motor");
    }
}

static void test_wheel(void)
{
    int level = hal_wheel_level();
    if (level < 0) {
        test_line(PORTCHECK_ABSENT, "wheel", "no brightness wheel");
    } else {
        test_line(level <= 100 ? PORTCHECK_OK : PORTCHECK_FAILED, "wheel",
                  "at %d %% (turn it and run again: it should follow)", level);
    }
}

/* 64 KB written, read back and compared: the card's whole path, with its speed. */
static void test_card(void)
{
    if (!has(PDA_FEAT_CARD)) {
        test_line(PORTCHECK_ABSENT, "card", "no card slot");
        return;
    }
    hal_fs_mkdir("/sd/PDA");
    uint64_t t0 = hal_time_ms();
    int fd = hal_fs_open(CARD_TMP, HAL_FS_WRITE);
    if (fd < 0) {
        test_line(PORTCHECK_FAILED, "card", "cannot write (%d): is a card in?", fd);
        return;
    }
    bool ok = true;
    for (int i = 0; i < CARD_BYTES / CARD_CHUNK && ok; i++) {
        for (int k = 0; k < CARD_CHUNK; k++) {
            s_buf[k] = (uint8_t)(i * 31 + k * 7);
        }
        ok = hal_fs_write(fd, s_buf, CARD_CHUNK) == CARD_CHUNK;
    }
    ok = hal_fs_close(fd) >= 0 && ok;
    uint64_t t1 = hal_time_ms();
    fd = ok ? hal_fs_open(CARD_TMP, HAL_FS_READ) : -1;
    int bad = -1;
    for (int i = 0; i < CARD_BYTES / CARD_CHUNK && fd >= 0 && bad < 0; i++) {
        if (hal_fs_read(fd, s_buf, CARD_CHUNK) != CARD_CHUNK) {
            bad = i * CARD_CHUNK;
            break;
        }
        for (int k = 0; k < CARD_CHUNK; k++) {
            if (s_buf[k] != (uint8_t)(i * 31 + k * 7)) {
                bad = i * CARD_CHUNK + k;
                break;
            }
        }
    }
    if (fd >= 0) {
        hal_fs_close(fd);
    }
    uint64_t t2 = hal_time_ms();
    hal_fs_remove(CARD_TMP);
    if (!ok || fd < 0) {
        test_line(PORTCHECK_FAILED, "card", "writing 64 KB failed");
    } else if (bad >= 0) {
        test_line(PORTCHECK_FAILED, "card", "64 KB read back wrong at byte %d", bad);
    } else {
        unsigned w = (unsigned)(t1 - t0), r = (unsigned)(t2 - t1);
        test_line(PORTCHECK_OK, "card", "64 KB written in %u ms (%u KB/s), read in %u ms (%u KB/s)", w,
                  w ? 64000u / w : 0, r, r ? 64000u / r : 0);
    }
}

static bool wifi_wait(int state, unsigned ms)
{
    for (unsigned t = 0; t < ms; t += 100) {
        if (hal_wifi_state() >= state) {
            return true;
        }
        port_sleep_ms(100);
    }
    return hal_wifi_state() >= state;
}

static void test_wifi(void)
{
    if (!has(PDA_FEAT_WIFI)) {
        test_line(PORTCHECK_ABSENT, "wifi", "no Wi-Fi");
        return;
    }
    bool was_on = hal_wifi_state() != HAL_WIFI_OFF;
    uint64_t t0 = hal_time_ms();
    hal_wifi_on();
    if (!wifi_wait(HAL_WIFI_READY, 15000)) {
        test_line(PORTCHECK_FAILED, "wifi", "the radio did not start in 15 s (state %d)", hal_wifi_state());
        if (!was_on) {
            hal_wifi_off();
        }
        return;
    }
    unsigned up = (unsigned)(hal_time_ms() - t0);
    hal_wifi_scan();
    int n = 0;
    for (int t = 0; t < 80 && n == 0; t++) { /* a scan takes 2-4 s */
        port_sleep_ms(100);
        n = hal_wifi_networks(s_nets, HAL_WIFI_SCAN_MAX);
    }
    if (!was_on) {
        hal_wifi_off();
    }
    test_line(PORTCHECK_OK, "wifi", "on in %u ms, %d network%s seen%s", up, n, n == 1 ? "" : "s",
              n ? "" : " (none near, or the antenna?)");
}

static void test_others(void)
{
    test_line(hal_irda_present() ? PORTCHECK_OK : PORTCHECK_ABSENT, "irda",
              hal_irda_present() ? "transceiver answers" : "no IrDA transceiver");
    test_line(hal_nfc_present() ? PORTCHECK_OK : PORTCHECK_ABSENT, "nfc",
              hal_nfc_present() ? "chip answers" : "no NFC chip");
    test_line(hal_torch_present() ? PORTCHECK_OK : PORTCHECK_ABSENT, "torch",
              hal_torch_present() ? "there (not lit here)" : "no torch");
    int mv = hal_battery_mv();
    if (mv > 0) {
        test_line(PORTCHECK_OK, "battery", "%d mV, %s", mv,
                  (hal_power_source() & HAL_PWR_USB) ? "on USB" : "on the battery");
    }
}

/* ---- The power states ------------------------------------------------------------------ */

static void state_begin(const char *id, int hold_s, const char *what)
{
    os_activity(); /* a person is at the bench: auto-off must not end the state */
    printf("@state %s|%d|%s\n", id, hold_s, what);
    fflush(stdout);
}

static void state_end(const char *id)
{
    printf("@state-end %s\n", id);
    fflush(stdout);
}

static void hold(int hold_s)
{
    port_sleep_ms(hold_s > 0 ? (unsigned)hold_s * 1000u : 50u);
}

/* Reads the card for the whole state, as an app opening a big file would. */
static void hold_card(int hold_s)
{
    int fd = hal_fs_open(CARD_TMP, HAL_FS_WRITE);
    if (fd < 0) {
        hold(hold_s);
        return;
    }
    memset(s_buf, 0x5A, sizeof(s_buf));
    for (int i = 0; i < 64; i++) {
        hal_fs_write(fd, s_buf, sizeof(s_buf));
    }
    hal_fs_close(fd);
    uint64_t end = hal_time_ms() + (hold_s > 0 ? (uint64_t)hold_s * 1000u : 50u);
    while (hal_time_ms() < end) {
        fd = hal_fs_open(CARD_TMP, HAL_FS_READ);
        if (fd < 0) {
            break;
        }
        while (hal_time_ms() < end && hal_fs_read(fd, s_buf, sizeof(s_buf)) > 0) {
        }
        hal_fs_close(fd);
    }
    hal_fs_remove(CARD_TMP);
    while (hal_time_ms() < end) {
        port_sleep_ms(100);
    }
}

static void power_states(int hold_s, bool sleep)
{
    hal_light_set(0);
    state_begin("awake", hold_s, "awake, screen showing, light off, radios off");
    hold(hold_s);
    state_end("awake");
    if (has(PDA_FEAT_LIGHT)) {
        hal_light_set(50);
        state_begin("light-50", hold_s, "awake, light at 50 %");
        hold(hold_s);
        state_end("light-50");
        hal_light_set(100);
        state_begin("light-100", hold_s, "awake, light at 100 %");
        hold(hold_s);
        state_end("light-100");
        hal_light_set(0);
    }
    if (has(PDA_FEAT_CARD)) {
        state_begin("card-read", hold_s, "awake, reading the card without a pause");
        hold_card(hold_s);
        state_end("card-read");
    }
    if (has(PDA_FEAT_WIFI) && hal_wifi_state() == HAL_WIFI_OFF) {
        hal_wifi_on();
        if (wifi_wait(HAL_WIFI_READY, 15000)) {
            state_begin("wifi-idle", hold_s, "awake, Wi-Fi on, not joined");
            hold(hold_s);
            state_end("wifi-idle");
        } else {
            test_line(PORTCHECK_FAILED, "wifi-idle", "the radio did not start in 15 s");
        }
        hal_wifi_off();
        port_sleep_ms(500); /* fully down before the next one */
    }
    if (sleep) {
        char a0[] = "sleep", a1[12];
        snprintf(a1, sizeof(a1), "%d", (hold_s > 0 ? hold_s : 1) * 1000);
        char *argv[] = {a0, a1};
        state_begin("sleep", hold_s,
                    "Pstate, SRAM0 kept, woken by the timer (the board restarts; USB goes away)");
        port_sleep_ms(300); /* the line out over USB first */
        if (!port_command(2, argv)) { /* only returns if it could not */
            test_line(PORTCHECK_ABSENT, "sleep", "this port has no timed sleep");
        }
        /* it came back without sleeping: a part said no (logged above) */
        state_end("sleep");
    }
}

void bringup_run(bringup_what_t what, int hold_s, bool sleep)
{
    memset(&s_sum, 0, sizeof(s_sum));
    printf("@bringup 1|%s|%s|%u\n", PDA_DEVICE_NAME, PORT_NAME, (unsigned)(port_big_size() >> 20));
    fflush(stdout);
    if (!port_big_ok(s_buf, sizeof(s_buf)) || !port_big_ok(s_nets, sizeof(s_nets))) {
        printf("@test memory|FAILED|no big memory (PSRAM) for the tests' buffers\n@done 0|0|1\n");
        return;
    }
    if (what & BRINGUP_PARTS) {
        drv_state_t st;
        const char *note, *name;
        for (int i = 0; (name = drv_info(i, &st, &note)) != NULL; i++) {
            printf("@part %s|%s|%s\n", name, drv_state_name(st), note);
        }
        fflush(stdout);
        portcheck_sum_t pc;
        portcheck_run(check_line, NULL, &pc);
        test_light();
        test_sound();
        test_wheel();
        test_card();
        test_wifi();
        test_others();
        s_sum.ok += pc.ok;
        s_sum.absent += pc.absent;
        s_sum.failed += pc.failed;
    }
    if (what & BRINGUP_POWER) {
        power_states(hold_s, sleep);
    }
    printf("@done %d|%d|%d\n", s_sum.ok, s_sum.absent, s_sum.failed);
    fflush(stdout);
}
