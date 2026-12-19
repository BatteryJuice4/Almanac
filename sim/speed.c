/*
 * speed.c — running at a device's speed (speed.h).
 */
#define _GNU_SOURCE /* syscall */
#include "speed.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __linux__
#include <linux/perf_event.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#include "os/bench.h"
#include "sim.h"

/*
 * The built-in devices. The RP2350's bench_int figure is an ESTIMATE until the console's
 * `bench` command runs on a board: this PC's figure scaled by clocks and a guess at
 * instructions per clock (docs/speed.md). Display: the Sharp panel's SPI at 2 MHz.
 * Storage: the card on SPI at 25 MHz (about 1.5 MB/s reading, 500 KB/s writing, the
 * Phase 5 target) and LittleFS on the QSPI flash (reads fast, writes slow: erasing).
 */
#define RP2350_RPS 4800.0
static const speed_device_t k_devices[] = {
    {"pc", "This PC (no slowing)", 0, 0, true, 16, 0, 0, 0, 0, 0, 0, 0},
    {"picoplus2w", "Pico Plus 2 W test board: RP2350B at 150 MHz, 8 MB PSRAM", 150, RP2350_RPS,
     false, 8, 2000000, 1500, 500, 300, 20000, 100, 200},
    {"rev0", "Almanac Rev 0: Pico Plus 2 W module, 150 MHz, 8 MB PSRAM", 150, RP2350_RPS, false,
     8, 2000000, 1500, 500, 300, 20000, 100, 200},
    {"rev1", "Almanac Rev 1: RP2350B at 150 MHz, 16 MB PSRAM", 150, RP2350_RPS, false, 16,
     2000000, 1500, 500, 300, 20000, 100, 200},
    {"rev1-300", "Rev 1 with its RP2350B at 300 MHz (to try; docs/speed.md)", 300, RP2350_RPS * 2,
     false, 16, 2000000, 1500, 500, 300, 20000, 100, 200},
    {"phone", "Flip phone (docs/phone.md), as fast as Rev 1", 150, RP2350_RPS, false, 16,
     16000000, 1500, 500, 300, 20000, 100, 200},
};
/* (phone, with a later chip: rev1's figures until one is chosen, docs/devices.md) */
#define REV1 3 /* the default, and what a profile file's missing keys are */
#define N_DEVICES (sizeof(k_devices) / sizeof(k_devices[0]))

static speed_device_t s_dev = {"rev1", "", 0, 0, false, 16, 0, 0, 0, 0, 0, 0, 0};
static bool s_dev_set;
static bool s_on, s_watch;
static double s_host_rps; /* 0 until measured */

/* the current stretch: since the last mark */
static double s_wall0, s_cpu0, s_excluded, s_io_s, s_lcd_s; /* s_io_s includes s_lcd_s */
static int s_flushes;
static int s_exclude_depth;
static double s_exclude_start;
static double s_lcd_done; /* when the bus has sent the last picture (device_now) */
/* totals while on */
static double s_busy_host, s_busy_device;
static speed_work_t s_work; /* since speed_take_work() */

static bool counting(void)
{
    return s_on || s_watch;
}

static double now_s(clockid_t c)
{
    struct timespec t;
    if (clock_gettime(c, &t) != 0) {
        clock_gettime(CLOCK_MONOTONIC, &t);
    }
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static double cpu_s(void)
{
    return now_s(CLOCK_THREAD_CPUTIME_ID);
}

static int s_instr_fd = -1; /* the instruction counter, or -1 */
static uint64_t s_instr0, s_instr_excl, s_instr_excl_start;

bool speed_count_instructions(void)
{
#ifdef __linux__
    struct perf_event_attr a = {.type = PERF_TYPE_HARDWARE,
                                .size = sizeof(a),
                                .config = PERF_COUNT_HW_INSTRUCTIONS,
                                .exclude_kernel = 1,
                                .exclude_hv = 1};
    s_instr_fd = (int)syscall(SYS_perf_event_open, &a, 0, -1, -1, 0);
#endif
    return s_instr_fd >= 0;
}

static uint64_t instr(void)
{
    uint64_t n = 0;
#ifdef __linux__
    if (s_instr_fd >= 0 && read(s_instr_fd, &n, sizeof(n)) != (ssize_t)sizeof(n)) {
        n = 0;
    }
#endif
    return n;
}

static double wall_s(void)
{
    return now_s(CLOCK_MONOTONIC);
}

const char *speed_device_names(void)
{
    return "pc, picoplus2w, rev0, rev1, rev1-300, phone";
}

const speed_device_t *speed_device(void)
{
    if (!s_dev_set) {
        s_dev = k_devices[REV1];
        s_dev_set = true;
    }
    return &s_dev;
}

/* A profile file: key=value lines, # comments; missing keys keep rev1's values. */
static bool load_file(const char *path, speed_device_t *d)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        return false;
    }
    *d = k_devices[REV1];
    snprintf(d->name, sizeof(d->name), "%s", path);
    d->bench_measured = false;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *h = strchr(line, '#');
        if (h) {
            *h = '\0';
        }
        char *eq = strchr(line, '=');
        if (!eq) {
            continue;
        }
        *eq = '\0';
        char *k = line, *v = eq + 1;
        while (*k == ' ' || *k == '\t') {
            k++;
        }
        for (char *e = k + strlen(k); e > k && (e[-1] == ' ' || e[-1] == '\t'); e--) {
            e[-1] = '\0';
        }
        while (*v == ' ' || *v == '\t') {
            v++;
        }
        v[strcspn(v, "\r\n")] = '\0';
        unsigned long n = strtoul(v, NULL, 10);
        if (!strcmp(k, "name")) {
            snprintf(d->name, sizeof(d->name), "%s", v);
        } else if (!strcmp(k, "label")) {
            snprintf(d->label, sizeof(d->label), "%s", v);
        } else if (!strcmp(k, "cpu_mhz")) {
            d->cpu_mhz = (unsigned)n;
        } else if (!strcmp(k, "bench")) {
            d->bench_rps = strtod(v, NULL);
        } else if (!strcmp(k, "bench_measured")) {
            d->bench_measured = n != 0 || !strcmp(v, "yes") || !strcmp(v, "true");
        } else if (!strcmp(k, "psram_mb")) {
            d->psram_mb = n == 8 ? 8 : 16;
        } else if (!strcmp(k, "lcd_bus_hz")) {
            d->lcd_bus_hz = (unsigned)n;
        } else if (!strcmp(k, "sd_read_kbs")) {
            d->sd_read_kbs = (unsigned)n;
        } else if (!strcmp(k, "sd_write_kbs")) {
            d->sd_write_kbs = (unsigned)n;
        } else if (!strcmp(k, "sd_op_us")) {
            d->sd_op_us = (unsigned)n;
        } else if (!strcmp(k, "flash_read_kbs")) {
            d->flash_read_kbs = (unsigned)n;
        } else if (!strcmp(k, "flash_write_kbs")) {
            d->flash_write_kbs = (unsigned)n;
        } else if (!strcmp(k, "flash_op_us")) {
            d->flash_op_us = (unsigned)n;
        } else {
            LOG_W("speed", "%s: unknown key %s", path, k);
        }
    }
    fclose(f);
    return true;
}

bool speed_set_device(const char *name)
{
    speed_device();
    for (size_t i = 0; i < N_DEVICES; i++) {
        if (!strcmp(name, k_devices[i].name)) {
            s_dev = k_devices[i];
            return true;
        }
    }
    speed_device_t d;
    if (load_file(name, &d)) {
        s_dev = d;
        return true;
    }
    return false;
}

/* bench_int's rounds a second on this PC: the best of a few runs of about 50 ms. */
static void measure_host(void)
{
    uint32_t rounds = 64;
    double best = 0;
    volatile uint32_t sink = 0;
    for (int tries = 0; tries < 12; tries++) {
        double t0 = cpu_s();
        sink += bench_int(rounds);
        double t = cpu_s() - t0;
        if (t < 0.02) {
            rounds *= 2;
            continue;
        }
        double rps = rounds / t;
        if (rps > best) {
            best = rps;
        }
        if (tries > 6) {
            break;
        }
    }
    (void)sink;
    s_host_rps = best > 0 ? best : 1e6;
    LOG_I("speed", "this PC: %.0f bench rounds a second", s_host_rps);
}

double speed_host_rps(void)
{
    if (s_host_rps == 0) {
        measure_host();
    }
    return s_host_rps;
}

double speed_ratio(void)
{
    const speed_device_t *d = speed_device();
    if (!counting() || d->bench_rps <= 0) {
        return 1.0;
    }
    double r = speed_host_rps() / d->bench_rps;
    return r < 1.0 ? 1.0 : r; /* a device faster than this PC can't be shown faster */
}

void speed_set(bool on)
{
    if (on && s_host_rps == 0) {
        measure_host();
    }
    s_on = on;
    s_busy_host = s_busy_device = 0;
    s_lcd_done = 0;
    speed_mark();
}

void speed_watch(bool on)
{
    if (on && s_host_rps == 0) {
        measure_host();
    }
    s_watch = on;
    memset(&s_work, 0, sizeof(s_work));
    speed_mark();
}

void speed_take_work(speed_work_t *w)
{
    *w = s_work;
    memset(&s_work, 0, sizeof(s_work));
}

bool speed_on(void)
{
    return s_on;
}

void speed_describe(char *out, int cap)
{
    const speed_device_t *d = speed_device();
    if (!s_on) {
        snprintf(out, (size_t)cap, "%s: off (as fast as this PC)", d->name);
        return;
    }
    snprintf(out, (size_t)cap, "%s: %.1fx slower than this PC%s; %.0f ms busy here = %.0f ms on the device",
             d->name, speed_ratio(), d->bench_measured ? "" : " (estimate)", s_busy_host * 1000,
             s_busy_device * 1000);
}

void speed_mark(void)
{
    s_wall0 = wall_s();
    s_cpu0 = cpu_s();
    s_instr0 = instr();
    s_instr_excl = 0;
    s_excluded = 0;
    s_io_s = s_lcd_s = 0;
    s_flushes = 0;
    s_exclude_depth = 0;
}

void speed_exclude_begin(void)
{
    if (counting() && s_exclude_depth++ == 0) {
        s_exclude_start = cpu_s();
        s_instr_excl_start = instr();
    }
}

void speed_exclude_end(void)
{
    if (counting() && s_exclude_depth > 0 && --s_exclude_depth == 0) {
        s_excluded += cpu_s() - s_exclude_start;
        s_instr_excl += instr() - s_instr_excl_start;
    }
}

static double s_carry_ms; /* headless: less than a millisecond, not yet passed */

static double device_now(void)
{
    return g_sim.headless ? ((double)hal_time_ms() + s_carry_ms) / 1000.0 : wall_s();
}

/* Lets `s` seconds go by. */
static void pass(double s)
{
    if (g_sim.headless) {
        s_carry_ms += s * 1000.0;
        uint32_t whole = (uint32_t)s_carry_ms;
        s_carry_ms -= whole;
        sim_advance_time(whole);
    } else if (s > 0.0005) {
        struct timespec ts = {(time_t)s, (long)((s - (double)(time_t)s) * 1e9)};
        while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {
        }
    }
}

uint32_t speed_lcd_left_ms(void)
{
    double left = s_on ? s_lcd_done - device_now() : 0;
    return left > 0 && left < 10 ? (uint32_t)(left * 1000.0 + 0.999) : 0;
}

void speed_sync(void)
{
    if (!counting()) {
        return;
    }
    double cpu = cpu_s() - s_cpu0 - s_excluded;
    if (cpu < 0) {
        cpu = 0;
    }
    double target = cpu * speed_ratio() + s_io_s - s_lcd_s;
    s_work.kinstr += (double)(instr() - s_instr0 - s_instr_excl) / 1000.0;
    s_work.host_ms += cpu * 1000;
    s_work.cpu_ms += cpu * speed_ratio() * 1000;
    s_work.lcd_ms += s_lcd_s * 1000;
    s_work.storage_ms += (s_io_s - s_lcd_s) * 1000;
    s_work.flushes += s_flushes;
    if (!s_on) {
        speed_mark();
        return;
    }
    s_busy_host += cpu;
    pass(g_sim.headless ? target : target - (wall_s() - s_wall0));
    if (s_lcd_s > 0) { /* a picture: after the one before */
        double left = s_lcd_done - device_now();
        if (left > 0 && left < 10) {
            pass(left);
            target += left;
        }
        s_lcd_done = device_now() + s_lcd_s;
    }
    s_busy_device += target;
    speed_mark();
}

void speed_lcd(int lines, int line_px, bool color)
{
    const speed_device_t *d = speed_device();
    if (!counting() || lines <= 0) {
        return;
    }
    s_flushes++;
    if (d->lcd_bus_hz == 0) {
        return;
    }
    /* A memory LCD frame: the mode byte, for each line its address, the pixels and a
     * trailer byte, and one more trailer (third_party/sharp-memory-lcd-driver). */
    int bpp = color ? 3 : 1;
    double s = ((double)lines * ((double)line_px * bpp / 8.0 + 2.0) + 2.0) * 8.0 / (double)d->lcd_bus_hz;
    s_lcd_s += s;
    s_io_s += s;
}

void speed_fs(bool sd, bool write, int bytes)
{
    const speed_device_t *d = speed_device();
    if (!counting()) {
        return;
    }
    unsigned op = sd ? d->sd_op_us : d->flash_op_us;
    if (bytes < 0) {
        s_io_s += op / 1e6;
        return;
    }
    unsigned kbs = sd ? (write ? d->sd_write_kbs : d->sd_read_kbs) : (write ? d->flash_write_kbs : d->flash_read_kbs);
    if (kbs > 0) {
        s_io_s += (double)bytes / ((double)kbs * 1024.0);
    }
}
