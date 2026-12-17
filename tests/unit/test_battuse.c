/* test_battuse.c — what used the battery (os/battuse.c): time and charge added by name and
 * kind, a holder's time shared, background runs counted, a full day's list giving the rest
 * to its last item, the time off counted as Standby after waking, days kept in their own
 * blocks and read back newest first, and the sums by name, largest first. */
#include <string.h>

#include "hal.h"
#include "os/battuse.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;
extern uint64_t g_fake_time_ms;

static battuse_day_t g_days[BATTUSE_DAYS];
static battuse_sum_t g_sum[64];

static const battuse_item_t *find(const battuse_day_t *d, int kind, const char *name)
{
    for (int i = 0; i < d->n; i++) {
        if (d->item[i].kind == kind && !strcmp(d->item[i].name, name)) {
            return &d->item[i];
        }
    }
    return NULL;
}

static void pass(uint32_t secs)
{
    for (uint32_t s = 0; s < secs; s += 60) {
        g_fake_time_ms += 60000;
        g_fake_rtc += 60;
        battuse_tick();
    }
}

static void test_basic(void)
{
    hal_fs_remove(BATTUSE_FILE);
    g_fake_rtc = 0; /* clock unset: nothing kept */
    battuse_init();
    battuse_add(BU_APP, "Memo Pad", 60, BATTUSE_MA_AWAKE, 0);
    CHECK_EQ(battuse_read(g_days, 1), 0);

    g_fake_rtc = 1797490800; /* 2026-12-17 07:00 UTC */
    battuse_init();
    battuse_hold_one(BU_APP, "Memo Pad");
    pass(600);
    const char *jobs[] = {"Mail", "Weather alerts"};
    battuse_hold(BU_BG, jobs, 2);
    pass(120);
    battuse_hold(BU_BG, jobs, 2); /* a second run */
    pass(60);
    battuse_hold(BU_APP, NULL, 0);
    pass(60); /* nobody: nothing for the processor */
    CHECK_EQ(battuse_read(g_days, 1), 1);
    const battuse_item_t *memo = find(&g_days[0], BU_APP, "Memo Pad");
    CHECK(memo != NULL);
    CHECK_EQ(memo->secs, 600);
    CHECK_EQ(memo->charge, 600u * BATTUSE_MA_AWAKE);
    const battuse_item_t *mail = find(&g_days[0], BU_BG, "Mail");
    CHECK(mail != NULL);
    CHECK_EQ(mail->times, 2);
    CHECK_EQ(mail->secs, 180);
    CHECK_EQ(mail->charge, 180u * BATTUSE_MA_BG / 2); /* shared with the weather */
    CHECK_EQ(g_days[0].n, 3);

    /* full: the last item takes the rest */
    char name[8];
    for (int i = 0; i < BATTUSE_ITEMS + 5; i++) {
        name[0] = 'a' + i;
        name[1] = '\0';
        battuse_add(BU_APP, name, 10, 10, 0);
    }
    CHECK_EQ(battuse_read(g_days, 1), 1);
    CHECK_EQ(g_days[0].n, BATTUSE_ITEMS);
    CHECK_EQ(g_days[0].item[BATTUSE_ITEMS - 1].secs, 10u * 9); /* its own and 8 more */
}

static void test_days(void)
{
    hal_fs_remove(BATTUSE_FILE);
    g_fake_rtc = 1797490800; /* 2026-12-17 07:00 UTC */
    battuse_init();
    battuse_add(BU_APP, "Clock", 100, 100, 0);
    battuse_add(BU_WIFI, "Wi-Fi", 100, 200, 0);
    battuse_save(true); /* off at 07:00 */
    g_fake_rtc += 26 * 3600; /* the next day, 09:00 */
    battuse_init();
    battuse_add(BU_APP, "Clock", 50, 100, 0);
    int n = battuse_read(g_days, 7);
    CHECK_EQ(n, 2);
    CHECK_EQ(g_days[0].day, g_days[1].day + 1);
    const battuse_item_t *standby = find(&g_days[0], BU_STANDBY, "Standby");
    CHECK(standby != NULL);
    CHECK_EQ(standby->secs, 26u * 3600);
    CHECK_EQ(g_days[0].off_at, 0);
    CHECK_EQ(g_days[1].off_at, 0); /* counted once */
    battuse_save(false);
    battuse_init(); /* a restart without turning off adds no more */
    CHECK_EQ(battuse_read(g_days, 1), 1);
    CHECK_EQ(find(&g_days[0], BU_STANDBY, "Standby")->secs, 26u * 3600);

    uint64_t total;
    int k = battuse_sum(g_days, n, g_sum, 64, &total);
    CHECK_EQ(k, 3);
    CHECK_EQ(total, 26u * 3600 * BATTUSE_MA_STANDBY + 150u * 100 + 100u * 200);
    CHECK(!strcmp(g_sum[0].name, "Standby")); /* largest first */
    CHECK(!strcmp(g_sum[1].name, "Wi-Fi"));
    CHECK(!strcmp(g_sum[2].name, "Clock"));
    CHECK_EQ(g_sum[2].secs[BU_APP], 150); /* both days */

    /* a day 14 days later takes the old one's block */
    g_fake_rtc += 14 * 86400;
    battuse_init();
    battuse_add(BU_APP, "Clock", 1, 1, 0);
    battuse_save(false);
    CHECK_EQ(battuse_read(g_days, BATTUSE_DAYS), 1);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_basic();
    test_days();
    TEST_MAIN_END();
}
