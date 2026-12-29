/* test_clock_alarm.c — the Clock's alarms (apps/clock/clock_alarm.c): the next time each rings
 * (every day, chosen days, once, off), the days' names, the file written and read back, the
 * next alarm armed with its label and sound (several at one minute ring together), and the old
 * single alarm in settings moved into the file. */
#include <stdio.h>
#include <string.h>

#include "apps/clock/clock_alarm.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/cfg.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;

#define CHECK_STR(a, b) CHECK(!strcmp((a), (b)))

#define THU_0900 1796893200 /* 2026-12-10 09:00 UTC, a Thursday */
#define DAY      86400

static void test_next(void)
{
    calarm_t a;
    calarm_new(&a);
    CHECK_EQ(a.minute, 420);
    CHECK_EQ(a.days, CALARM_EVERY_DAY);
    CHECK(a.on);
    int64_t thu_0000 = THU_0900 - 9 * 3600;
    CHECK_EQ(calarm_next(&a, thu_0000), thu_0000 + 420 * 60);        /* today at 7:00 */
    CHECK_EQ(calarm_next(&a, THU_0900), thu_0000 + DAY + 420 * 60);  /* tomorrow */
    a.days = CALARM_WEEKDAYS;
    CHECK_EQ(calarm_next(&a, THU_0900 + DAY), thu_0000 + 4 * DAY + 420 * 60); /* Fri 9:00 -> Mon */
    a.days = 1u << 4; /* Thursdays only */
    CHECK_EQ(calarm_next(&a, THU_0900), thu_0000 + 7 * DAY + 420 * 60);
    a.days = 0; /* once: the next 7:00 */
    CHECK_EQ(calarm_next(&a, THU_0900), thu_0000 + DAY + 420 * 60);
    a.on = false;
    CHECK_EQ(calarm_next(&a, THU_0900), -1);
}

static void test_days_text(void)
{
    char b[48];
    calarm_days_text(CALARM_EVERY_DAY, b, sizeof(b));
    CHECK_STR(b, "Every day");
    calarm_days_text(CALARM_WEEKDAYS, b, sizeof(b));
    CHECK_STR(b, "Weekdays");
    calarm_days_text(CALARM_WEEKENDS, b, sizeof(b));
    CHECK_STR(b, "Weekends");
    calarm_days_text(0, b, sizeof(b));
    CHECK_STR(b, "Once");
    calarm_days_text((1u << 1) | (1u << 3) | (1u << 5), b, sizeof(b));
    CHECK_STR(b, "Mon, Wed, Fri");
}

static void test_file_and_arm(void)
{
    hal_fs_remove(CALARM_FILE);
    g_fake_rtc = THU_0900;
    calarm_init(); /* no file, no old settings: nothing */
    CHECK(!fs_exists(CALARM_FILE));
    CHECK_EQ(alarm_get(ALARM_CLOCK), -1);
    calarm_t a[3], b[4];
    calarm_new(&a[0]);
    a[0].minute = 10 * 60;
    snprintf(a[0].label, sizeof(a[0].label), "Tea \"now\"");
    snprintf(a[0].sound, sizeof(a[0].sound), "rise");
    calarm_new(&a[1]);
    a[1].minute = 10 * 60;
    a[1].days = CALARM_WEEKDAYS;
    a[1].radio = true;
    calarm_new(&a[2]);
    a[2].minute = 9 * 60 + 30;
    a[2].on = false;
    CHECK(calarm_save(a, 3));
    CHECK_EQ(calarm_load(b, 4), 3);
    CHECK_STR(b[0].label, "Tea \"now\"");
    CHECK_STR(b[0].sound, "rise");
    CHECK_EQ(b[1].days, CALARM_WEEKDAYS);
    CHECK(b[1].radio);
    CHECK(!b[2].on);
    CHECK_EQ(b[2].minute, 570);
    CHECK_EQ(calarm_load(b, 2), 2); /* no more than asked for */
    /* 9:30 is off: both 10:00 alarms ring together, with the first one's sound */
    CHECK_EQ(alarm_get(ALARM_CLOCK), THU_0900 + 3600);
    calarm_set_default_sound("chime");
    CHECK_STR(calarm_default_sound(), "chime");
    calarm_set_default_sound("");
    CHECK_EQ(calarm_save(a, 0), true);
    CHECK_EQ(calarm_load(b, 4), 0);
    CHECK_EQ(alarm_get(ALARM_CLOCK), -1);
}

static void test_old_alarm(void)
{
    hal_fs_remove(CALARM_FILE);
    g_fake_rtc = THU_0900;
    cfg_set_int("clock.alarm", 450);
    cfg_set_bool("clock.alarm_on", true);
    cfg_set_bool("clock.radio", true);
    calarm_init();
    calarm_t b[2];
    CHECK_EQ(calarm_load(b, 2), 1);
    CHECK_EQ(b[0].minute, 450);
    CHECK(b[0].on);
    CHECK(b[0].radio);
    CHECK_EQ(b[0].days, CALARM_EVERY_DAY);
    CHECK_EQ(alarm_get(ALARM_CLOCK), THU_0900 - 9 * 3600 + DAY + 450 * 60);
    /* once there is a file, the settings are left alone */
    cfg_set_int("clock.alarm", 500);
    calarm_init();
    CHECK_EQ(calarm_load(b, 2), 1);
    CHECK_EQ(b[0].minute, 450);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    cfg_load();
    test_next();
    test_days_text();
    test_file_and_arm();
    test_old_alarm();
    TEST_MAIN_END();
}
