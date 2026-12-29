/* test_clock_timer.c — the Clock's timers (apps/clock/clock_timer.c): timers started,
 * paused and reset; what is due when (the alert's text, timers reset, the focus timer
 * moving between work and break); the stopwatch; the file read back after a restart, a
 * running stopwatch counting the seconds the OS was off. */
#include <stdio.h>
#include <string.h>

#include "apps/clock/clock_timer.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;
extern uint64_t g_fake_time_ms;

static void test_format(void)
{
    char b[24];
    ctimer_format(0, b, sizeof(b));
    CHECK(!strcmp(b, "0:00"));
    ctimer_format(605, b, sizeof(b));
    CHECK(!strcmp(b, "10:05"));
    ctimer_format(3723, b, sizeof(b));
    CHECK(!strcmp(b, "1:02:03"));
    ctimer_format_ms(12345, b, sizeof(b));
    CHECK(!strcmp(b, "0:12.3"));
}

static void test_timers(void)
{
    hal_fs_remove(CTIMER_FILE);
    g_fake_rtc = 1796893200; /* 2026-12-10 09:00 UTC */
    ctimer_init();
    ctimer_state_t *s = ctimer();
    CHECK_EQ(s->n, 0);
    CHECK_EQ(alarm_get(ALARM_TIMER), -1);
    int tea = ctimer_add("Tea", 180), eggs = ctimer_add("Eggs", 420);
    CHECK_EQ(tea, 0);
    CHECK_EQ(eggs, 1);
    int64_t t0 = g_fake_rtc;
    ctimer_start(tea, t0);
    ctimer_start(eggs, t0 + 10);
    ctimer_arm();
    CHECK_EQ(alarm_get(ALARM_TIMER), t0 + 180);
    CHECK_EQ(ctimer_left(&s->t[tea], t0 + 60), 120);
    ctimer_pause(eggs, t0 + 70); /* 60 s gone: 360 left */
    CHECK_EQ(s->t[eggs].left, 360);
    CHECK_EQ(s->t[eggs].end, 0);
    CHECK_EQ(ctimer_next(s), t0 + 180);

    char msg[ALARM_LABEL_MAX];
    CHECK_EQ(ctimer_due(s, t0 + 179, msg, sizeof(msg)), 0);
    CHECK_EQ(ctimer_due(s, t0 + 180, msg, sizeof(msg)), 1);
    CHECK(!strcmp(msg, "Tea is done\n3:00 timer"));
    CHECK_EQ(s->t[tea].end, 0);
    CHECK_EQ(s->t[tea].left, 180); /* reset */
    CHECK_EQ(ctimer_next(s), -1);

    /* two at once */
    ctimer_start(tea, t0 + 200);
    ctimer_start(eggs, t0 + 20); /* 360 left: ends at t0 + 380 */
    CHECK_EQ(ctimer_due(s, t0 + 400, msg, sizeof(msg)), 2);
    CHECK(!strcmp(msg, "Tea and 1 more\nare done"));
    ctimer_delete(tea);
    CHECK_EQ(s->n, 1);
    CHECK(!strcmp(s->t[0].name, "Eggs"));
    for (int i = 0; i < CTIMER_MAX + 2; i++) {
        ctimer_add("More", 60);
    }
    CHECK_EQ(s->n, CTIMER_MAX);
    CHECK_EQ(ctimer_add("Full", 60), -1);
}

static void test_focus(void)
{
    hal_fs_remove(CTIMER_FILE);
    ctimer_init();
    ctimer_state_t *s = ctimer();
    int64_t t0 = g_fake_rtc;
    s->work_min = 25;
    s->break_min = 5;
    CHECK_EQ(ctimer_focus_left(t0), 25 * 60);
    ctimer_focus_start(t0);
    CHECK_EQ(ctimer_next(s), t0 + 1500);
    char msg[ALARM_LABEL_MAX];
    CHECK_EQ(ctimer_due(s, t0 + 1500, msg, sizeof(msg)), 1);
    CHECK(!strcmp(msg, "Time for a break\n5 min break"));
    CHECK_EQ(s->phase, FOCUS_BREAK);
    CHECK_EQ(s->rounds, 1);
    CHECK_EQ(s->phase_end, t0 + 1800);
    CHECK_EQ(ctimer_due(s, t0 + 1800, msg, sizeof(msg)), 1);
    CHECK(!strcmp(msg, "Back to work\n25 min of work"));
    CHECK_EQ(s->phase_end, t0 + 3300);
    /* off for hours: the phase starts again from then */
    CHECK_EQ(ctimer_due(s, t0 + 20000, msg, sizeof(msg)), 1);
    CHECK_EQ(s->phase, FOCUS_BREAK);
    CHECK_EQ(s->phase_end, t0 + 20000 + 300);
    ctimer_focus_stop();
    CHECK_EQ(ctimer_next(s), -1);
}

static void test_watch_and_file(void)
{
    hal_fs_remove(CTIMER_FILE);
    ctimer_init();
    ctimer_state_t *s = ctimer();
    g_fake_time_ms = 1000;
    ctimer_sw_start();
    g_fake_time_ms += 1500;
    ctimer_sw_lap();
    g_fake_time_ms += 500;
    CHECK_EQ(ctimer_sw_ms(), 2000);
    ctimer_sw_stop();
    g_fake_time_ms += 9000;
    CHECK_EQ(ctimer_sw_ms(), 2000); /* stopped */
    ctimer_sw_start();
    g_fake_time_ms += 1000;
    CHECK_EQ(ctimer_sw_ms(), 3000);
    int tea = ctimer_add("Tea \"green\"", 120);
    ctimer_start(tea, g_fake_rtc);
    s->work_min = 40;
    ctimer_save();

    /* a restart 60 seconds later */
    g_fake_rtc += 60;
    ctimer_init();
    CHECK_EQ(s->n, 1);
    CHECK(!strcmp(s->t[0].name, "Tea \"green\""));
    CHECK_EQ(ctimer_left(&s->t[0], g_fake_rtc), 60);
    CHECK_EQ(alarm_get(ALARM_TIMER), g_fake_rtc + 60);
    CHECK_EQ(s->work_min, 40);
    CHECK(s->sw_on);
    CHECK_EQ(s->sw_nlaps, 1);
    CHECK_EQ(s->sw_laps[0], 1500);
    /* across a restart only the clock counts: its 60 s (the fake clock stood still while
     * the run went on a second by milliseconds) */
    CHECK_EQ(ctimer_sw_ms(), 2000 + 60000);
    ctimer_sw_reset();
    CHECK_EQ(ctimer_sw_ms(), 0);
    CHECK_EQ(s->sw_nlaps, 0);
}

/* Timer sounds: the first to end gives its own ("" = the timers' sound), worked out without
 * changing anything; kept in the file. */
static void test_sounds(void)
{
    hal_fs_remove(CTIMER_FILE);
    ctimer_init();
    ctimer_state_t *s = ctimer();
    CHECK_EQ(s->cap, CTIMER_MAX);
    int64_t t0 = g_fake_rtc;
    int tea = ctimer_add("Tea", 60), eggs = ctimer_add("Eggs", 120);
    snprintf(s->t[eggs].sound, sizeof(s->t[eggs].sound), "rise");
    ctimer_start(tea, t0);
    ctimer_start(eggs, t0);
    char msg[ALARM_LABEL_MAX];
    const char *snd = NULL;
    ctimer_due_text(s, t0 + 60, msg, sizeof(msg), &snd);
    CHECK(snd && !strcmp(snd, ""));
    CHECK(!strcmp(msg, "Tea is done\n1:00 timer"));
    CHECK_EQ(s->t[tea].end, t0 + 60); /* nothing changed */
    ctimer_pause(tea, t0 + 30);
    ctimer_due_text(s, t0 + 120, msg, sizeof(msg), &snd);
    CHECK(!strcmp(snd, "rise"));
    CHECK(!strcmp(msg, "Eggs is done\n2:00 timer"));
    ctimer_set_default_sound("chime");
    CHECK(!strcmp(ctimer_default_sound(), "chime"));
    ctimer_save();
    ctimer_init();
    CHECK_EQ(s->n, 2);
    CHECK(!strcmp(s->t[0].sound, ""));
    CHECK(!strcmp(s->t[1].sound, "rise"));
    CHECK_EQ(alarm_get(ALARM_TIMER), t0 + 120);
    ctimer_set_default_sound("");
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_format();
    test_timers();
    test_focus();
    test_sounds();
    test_watch_and_file();
    TEST_MAIN_END();
}
