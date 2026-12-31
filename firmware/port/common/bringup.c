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
#include <stdlib.h>
#include <string.h>

#include "drivers/drv.h"
#include "hal.h"
#include "os/os.h"
#include "os/portcheck.h"
#include "os/speech.h"
#include "os/speech_ja.h"
#include "pda.h"
#include "port.h"

#define CARD_TMP   "/sd/PDA/bringup.tmp"
#define CARD_BYTES (64 * 1024)
#define CARD_CHUNK 4096

#define CARD_DIR     "/sd/PDA/bringup"
#define CARD_RUN     CARD_DIR "/run.txt"     /* what to run, put there by a person */
#define CARD_RAN     CARD_DIR "/run.done"    /* the same after it started: it runs once */
#define CARD_LOG     CARD_DIR "/log.txt"     /* every line, each after its time in ms */
#define CARD_PENDING CARD_DIR "/sleep.pending" /* ended in Pstate: the next start adds how */
#define CARD_WAIT_S  30                      /* the countdown, for unplugging USB */

static portcheck_sum_t s_sum;
static int s_log = -1; /* the card run's log, open while it runs */

/* Every line goes to the console and, in a card run, to the log with the time since the
 * start in front (tools/bringup.py --card-log lines it up with the meter's recording). */
static void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *fmt, ...)
{
    char line[200];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n < 0) {
        return;
    }
    fputs(line, stdout);
    fflush(stdout);
    if (s_log >= 0) {
        char stamp[24];
        int k = snprintf(stamp, sizeof(stamp), "%llu ", (unsigned long long)hal_time_ms());
        hal_fs_write(s_log, stamp, k);
        hal_fs_write(s_log, line, (int)strlen(line));
    }
}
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
    out("@test %s|%s|%s\n", what, portcheck_verdict(v), detail);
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
    out("@check %s|%s|%s\n", l->what, portcheck_verdict(l->verdict), l->detail);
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

/* A 2 kHz beep of ms on the buzzer, else the speaker (tones.c), waiting till it ends. */
static void beep(int ms)
{
    int outs = hal_tone_outs();
    if (!outs) {
        return;
    }
    hal_tone_t t = {2000, (uint16_t)ms, false};
    hal_tone_out(outs & HAL_TONE_BUZZER ? HAL_TONE_BUZZER : HAL_TONE_SPEAKER, 80);
    hal_tones(&t, 1, 1);
    port_sleep_ms((unsigned)ms + 50);
}

static void test_sound(void)
{
    int outs = hal_tone_outs();
    if (outs & HAL_TONE_BUZZER) {
        hal_buzzer(2000);
        port_sleep_ms(300);
        hal_buzzer(0);
        test_line(PORTCHECK_OK, "buzzer", "2 kHz for 0.3 s (heard?)");
    } else {
        test_line(PORTCHECK_ABSENT, "buzzer", "no buzzer");
    }
    if (outs & HAL_TONE_SPEAKER) {
        hal_tone_t t = {2000, 300, false};
        hal_tone_out(HAL_TONE_SPEAKER, 80);
        hal_tones(&t, 1, 1);
        port_sleep_ms(400);
        test_line(PORTCHECK_OK, "alert tone", "2 kHz on the speaker for 0.3 s (heard?)");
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

/* Text read aloud (os/speech.c), run in the OS loop: how long a voice takes to open from the
 * card, and whether the processor makes the sound as fast as it plays. */
static speech_bench_t s_bench;
static int s_bench_err;

static void bench_job(void *arg)
{
    s_bench_err = speech_bench((const char *)arg, &s_bench);
}

/* Without the OS's loop the bench runs on a task of its own, started for it and ended after: the
 * console's 6 KB stack is too small to open a voice (tools/stackuse.py: about 9 KB with the
 * Japanese one), and keeping a bigger console stack for this would cost SRAM all the time. */
#define BENCH_STACK (12u * 1024u)
static port_sem_t s_bench_done;
static void bench_task(void *arg)
{
    bench_job(arg);
    port_sem_give(s_bench_done);
}

/* One voice's bench (NULL: the user's) as a line named name. */
static void bench_voice(const char *tag, const char *name)
{
    if (os_job_post(bench_job, (void *)tag)) {
        for (unsigned t = 0; !os_job_done() && t < 120000; t += 50) {
            port_sleep_ms(50);
        }
        if (!os_job_done()) {
            test_line(PORTCHECK_FAILED, name, "the OS did not run it in 2 minutes");
            return;
        }
    } else { /* the OS is not running */
        if (!s_bench_done) {
            s_bench_done = port_sem_new();
        }
        if (!s_bench_done || !port_task("bench", bench_task, (void *)tag, BENCH_STACK, PORT_PRIO_NORMAL)) {
            test_line(PORTCHECK_FAILED, name, "no memory for its task (%u KB)", (unsigned)(BENCH_STACK / 1024));
            return;
        }
        if (!port_sem_take(s_bench_done, 120000)) {
            test_line(PORTCHECK_FAILED, name, "it did not finish in 2 minutes");
            return;
        }
    }
    if (s_bench_err == SPEECH_NO_VOICE) {
        test_line(PORTCHECK_ABSENT, name, "no voice in PDA/voices on the card");
    } else if (s_bench_err == SPEECH_BUSY) {
        test_line(PORTCHECK_ABSENT, name, "a voice is in use: stop reading aloud and run it again");
    } else if (s_bench_err != SPEECH_OK) {
        test_line(PORTCHECK_FAILED, name, "%s: %s", s_bench.tag, speech_err_text(s_bench_err));
    } else {
        unsigned pct = s_bench.sound_ms ? (unsigned)(100u * s_bench.make_ms / s_bench.sound_ms) : 0;
        char peak[40] = "";
        if (s_bench.peak_kb) {
            snprintf(peak, sizeof(peak), ", %u KB at most", (unsigned)s_bench.peak_kb);
        }
        test_line(pct <= 100 ? PORTCHECK_OK : PORTCHECK_FAILED, name,
                  "%s opened in %u ms (%u KB of the app heap%s%s); %u ms of sound made in %u ms (%u %%%s)",
                  s_bench.tag, (unsigned)s_bench.open_ms, (unsigned)s_bench.app_kb,
                  s_bench.lent ? ", memory lent" : "", peak, (unsigned)s_bench.sound_ms,
                  (unsigned)s_bench.make_ms, pct, pct <= 100 ? "" : ": slower than it plays");
    }
}

static void test_speech(void)
{
    bench_voice(NULL, "speech");
    /* Japanese (os/speech_ja.c), the heaviest, when it is on the card and was not the first */
    const char *have[SPEECH_VOICES];
    int n = speech_voices(have, SPEECH_VOICES);
    for (int i = 0; i < n; i++) {
        if (!strcmp(have[i], SJA_TAG) && strcmp(s_bench.tag, SJA_TAG)) {
            bench_voice(SJA_TAG, "speech-ja");
        }
    }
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
    out("@state %s|%d|%s\n", id, hold_s, what);
    fflush(stdout);
}

static void state_end(const char *id)
{
    out("@state-end %s\n", id);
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
        bool card = s_log >= 0;
        if (card) { /* everything on the card before the board stops */
            hal_fs_close(s_log);
            s_log = -1;
            int fd = hal_fs_open(CARD_PENDING, HAL_FS_WRITE);
            if (fd >= 0) {
                hal_fs_close(fd);
            }
        }
        bool done = port_command(2, argv); /* only returns if it could not sleep */
        if (card) { /* still here: the log goes on */
            hal_fs_remove(CARD_PENDING);
            s_log = hal_fs_open(CARD_LOG, HAL_FS_WRITE | HAL_FS_APPEND);
        }
        if (!done) {
            test_line(PORTCHECK_ABSENT, "sleep", "this port has no timed sleep");
        }
        /* it came back without sleeping: a part said no (logged above) */
        state_end("sleep");
    }
}

void bringup_run(bringup_what_t what, int hold_s, bool sleep)
{
    memset(&s_sum, 0, sizeof(s_sum));
    out("@bringup 1|%s|%s|%u\n", PDA_DEVICE_NAME, PORT_NAME, (unsigned)(port_big_size() >> 20));
    fflush(stdout);
    if (!port_big_ok(s_buf, sizeof(s_buf)) || !port_big_ok(s_nets, sizeof(s_nets))) {
        out("@test memory|FAILED|no big memory (PSRAM) for the tests' buffers\n@done 0|0|1\n");
        return;
    }
    if (what & BRINGUP_PARTS) {
        drv_state_t st;
        const char *note, *name;
        for (int i = 0; (name = drv_info(i, &st, &note)) != NULL; i++) {
            out("@part %s|%s|%s\n", name, drv_state_name(st), note);
        }
        fflush(stdout);
        portcheck_sum_t pc;
        portcheck_run(check_line, NULL, &pc);
        test_light();
        test_sound();
        test_wheel();
        test_card();
        test_wifi();
        test_speech();
        test_others();
        s_sum.ok += pc.ok;
        s_sum.absent += pc.absent;
        s_sum.failed += pc.failed;
    }
    if (what & BRINGUP_POWER) {
        power_states(hold_s, sleep);
    }
    out("@done %d|%d|%d\n", s_sum.ok, s_sum.absent, s_sum.failed);
    fflush(stdout);
}

/* ---- From the card (no USB) ------------------------------------------------------------ */

/* The start after a card run's Pstate: how it went, at the end of the log. */
static void card_after_sleep(void)
{
    hal_fs_entry_t e;
    if (hal_fs_stat(CARD_PENDING, &e) != 0) {
        return;
    }
    hal_fs_remove(CARD_PENDING);
    s_log = hal_fs_open(CARD_LOG, HAL_FS_WRITE | HAL_FS_APPEND);
    if (s_log < 0) {
        return;
    }
    char note[120];
    if (port_wake_note(note, sizeof(note))) {
        out("%s\n", note);
    } else {
        out("started again, but not from a Pstate wake (power lost, or the sleep failed)\n");
    }
    out("@woke\n");
    hal_fs_close(s_log);
    s_log = -1;
}

bool bringup_from_card(void)
{
    if (!hal_fs_mounted("/sd")) {
        return false;
    }
    card_after_sleep();
    char text[64];
    int fd = hal_fs_open(CARD_RUN, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    int n = hal_fs_read(fd, text, sizeof(text) - 1);
    hal_fs_close(fd);
    text[n > 0 ? n : 0] = '\0';
    /* once only, even if it ends in Pstate or the power goes: run.done holds it for next time */
    hal_fs_rename(CARD_RUN, CARD_RAN);

    bringup_what_t what = BRINGUP_ALL;
    int hold_s = 10, wait_s = CARD_WAIT_S;
    bool sleep = false;
    char *save = NULL;
    for (char *t = strtok_r(text, " \t\r\n", &save); t; t = strtok_r(NULL, " \t\r\n", &save)) {
        if (!strcmp(t, "bringup") || !strcmp(t, "all")) {
            continue;
        } else if (!strcmp(t, "parts")) {
            what = BRINGUP_PARTS;
        } else if (!strcmp(t, "power")) {
            what = BRINGUP_POWER;
        } else if (!strcmp(t, "sleep")) {
            sleep = true;
        } else if (!strncmp(t, "wait=", 5)) {
            wait_s = atoi(t + 5);
        } else if (t[0] >= '0' && t[0] <= '9') {
            hold_s = atoi(t);
        }
    }
    s_log = hal_fs_open(CARD_LOG, HAL_FS_WRITE);
    out("@card 1|%d|%d|%d|%d\n", (int)what, hold_s, sleep, wait_s);
    /* a beep now and when it begins: unplug USB (and start the meter's recording) between */
    if (has(PDA_FEAT_SOUND)) {
        beep(150);
    }
    out("bring-up from the card in %d s: unplug USB now\n", wait_s);
    for (int i = 0; i < wait_s; i++) {
        os_activity(); /* auto-off must not come first */
        port_sleep_ms(1000);
    }
    if (has(PDA_FEAT_SOUND)) {
        beep(150);
        port_sleep_ms(800); /* the beep's own current kept out of the first state */
    }
    bringup_run(what, hold_s, sleep);
    if (s_log >= 0) {
        hal_fs_close(s_log);
        s_log = -1;
    }
    return true;
}
