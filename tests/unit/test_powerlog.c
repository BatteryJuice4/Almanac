/* test_powerlog.c — the power history (os/powerlog.c): records appended, nothing written
 * while the clock is unset, the newest read back oldest first, samples every 30 minutes,
 * plugging noted once, and a long file trimmed to the newest POWERLOG_MAX at start. */
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/fs.h"
#include "os/powerlog.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;
extern uint64_t g_fake_time_ms;

static powerlog_rec_t g_r[POWERLOG_MAX + 8];

static void test_basic(void)
{
    hal_fs_remove(POWERLOG_FILE);
    g_fake_rtc = 0;
    powerlog_init();
    powerlog_note(PWRLOG_START); /* clock unset: not kept */
    CHECK_EQ(powerlog_read(g_r, 10), 0);

    g_fake_rtc = 1796742000; /* 2026-12-08 15:00 UTC */
    powerlog_note(PWRLOG_START);
    g_fake_rtc += 60;
    powerlog_note(PWRLOG_OFF);
    g_fake_rtc += 3600;
    powerlog_note(PWRLOG_ON);
    CHECK_EQ(powerlog_read(g_r, 10), 3);
    CHECK_EQ(g_r[0].kind, PWRLOG_START);
    CHECK_EQ(g_r[2].kind, PWRLOG_ON);
    CHECK_EQ((int64_t)g_r[2].time, g_fake_rtc);
    CHECK_EQ(g_r[0].percent, -1); /* the fake HAL has no battery reading */
    CHECK_EQ(g_r[0].mv, 0);
    CHECK_EQ(powerlog_read(g_r, 2), 2); /* the newest two */
    CHECK_EQ(g_r[0].kind, PWRLOG_OFF);

    /* a reading 30 minutes after the last record, not before */
    g_fake_time_ms += (uint64_t)(POWERLOG_SAMPLE_S - 1) * 1000u;
    powerlog_note(PWRLOG_ON); /* resets the wait */
    g_fake_time_ms += (uint64_t)(POWERLOG_SAMPLE_S - 1) * 1000u;
    powerlog_tick();
    CHECK_EQ(powerlog_read(g_r, 10), 4);
    g_fake_time_ms += 1000u;
    powerlog_tick();
    CHECK_EQ(powerlog_read(g_r, 10), 5);
    CHECK_EQ(g_r[4].kind, PWRLOG_SAMPLE);

    /* the source unchanged (the fake HAL is always on battery): nothing noted */
    powerlog_power_changed();
    CHECK_EQ(powerlog_read(g_r, 10), 5);
}

static void test_trim(void)
{
    hal_fs_remove(POWERLOG_FILE);
    g_fake_rtc = 1796742000;
    int total = 2 * POWERLOG_MAX + 5;
    for (int i = 0; i < total; i++) {
        g_fake_rtc = 1796742000 + i;
        powerlog_note(PWRLOG_SAMPLE);
    }
    hal_fs_entry_t st;
    CHECK(hal_fs_stat(POWERLOG_FILE, &st) == 0);
    CHECK_EQ((int)st.size, total * 8);
    powerlog_init(); /* trims */
    CHECK(hal_fs_stat(POWERLOG_FILE, &st) == 0);
    CHECK_EQ((int)st.size, POWERLOG_MAX * 8);
    int n = powerlog_read(g_r, POWERLOG_MAX + 8);
    CHECK_EQ(n, POWERLOG_MAX);
    CHECK_EQ((int64_t)g_r[0].time, 1796742000 + total - POWERLOG_MAX);
    CHECK_EQ((int64_t)g_r[n - 1].time, 1796742000 + total - 1);
    powerlog_init(); /* short enough now: left alone */
    CHECK(hal_fs_stat(POWERLOG_FILE, &st) == 0);
    CHECK_EQ((int)st.size, POWERLOG_MAX * 8);
}

static powerlog_rec_t rec(int hour, int kind, int percent)
{
    powerlog_rec_t r = {0};
    r.time = 1796742000 + hour * 3600;
    r.kind = (uint8_t)kind;
    r.percent = (int8_t)percent;
    return r;
}

static void test_left(void)
{
    /* 10 % in 20 hours: 50 % lasts 100 */
    powerlog_rec_t a[] = {rec(0, PWRLOG_START, 90), rec(10, PWRLOG_SAMPLE, 85),
                          rec(20, PWRLOG_SAMPLE, 80)};
    CHECK_EQ(powerlog_hours_left(a, 3, 50), 100);
    CHECK_EQ(powerlog_hours_left(a, 2, 50), -1); /* under 12 hours */
    CHECK_EQ(powerlog_hours_left(a, 3, -1), -1);
    CHECK_EQ(powerlog_hours_left(a, 0, 50), -1);
    /* charging is left out */
    powerlog_rec_t b[] = {rec(0, PWRLOG_SAMPLE, 90), rec(20, PWRLOG_SAMPLE, 80),
                          rec(21, PWRLOG_PLUG, 80), rec(22, PWRLOG_SAMPLE, 99),
                          rec(23, PWRLOG_UNPLUG, 100), rec(43, PWRLOG_SAMPLE, 90)};
    CHECK_EQ(powerlog_hours_left(b, 6, 50), 100);
    /* hardly used: nothing to say yet */
    powerlog_rec_t c[] = {rec(0, PWRLOG_SAMPLE, 90), rec(40, PWRLOG_SAMPLE, 89)};
    CHECK_EQ(powerlog_hours_left(c, 2, 89), -1);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_basic();
    test_trim();
    test_left();
    TEST_MAIN_END();
}
