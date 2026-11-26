/*
 * test_battery.c — battery percent from voltage (os/battery.c) and the BQ25185 status
 * pins' meaning (drivers/bq25185.h, SLUSF65B Table 6-2).
 */
#include "drivers/bq25185.h"
#include "os/battery.h"
#include "test.h"

static void test_curve(void)
{
    CHECK_EQ(battery_percent_of(-1, 0), -1);
    CHECK_EQ(battery_percent_of(0, 0), -1);
    CHECK_EQ(battery_percent_of(3000, 0), 0);
    CHECK_EQ(battery_percent_of(3400, 0), 0);
    CHECK_EQ(battery_percent_of(3820, 0), 50); /* table points */
    CHECK_EQ(battery_percent_of(3680, 0), 10);
    CHECK_EQ(battery_percent_of(4150, 0), 100);
    CHECK_EQ(battery_percent_of(4250, 0), 100);
    CHECK_EQ(battery_percent_of(3795, 0), 42); /* 3790..3820 = 40..50, rounded */
    CHECK_EQ(battery_percent_of(3401, 0), 0);
    CHECK_EQ(battery_percent_of(4149, 0), 100); /* 99.9 rounds up */
    /* Never goes down as the voltage goes up. */
    int last = 0;
    for (int mv = 3300; mv <= 4300; mv++) {
        int p = battery_percent_of(mv, 0);
        CHECK(p >= last && p <= 100);
        last = p;
    }
}

static void test_charging(void)
{
    unsigned chg = HAL_PWR_USB | HAL_PWR_CHARGING;
    CHECK_EQ(battery_percent_of(3920, chg), battery_percent_of(3820, 0));
    CHECK_EQ(battery_percent_of(4200, chg), 94); /* 4100 mV at rest */
    CHECK_EQ(battery_percent_of(4300, chg), 99); /* not 100 until the charger says done */
    CHECK_EQ(battery_percent_of(4400, chg), 99);
    CHECK_EQ(battery_percent_of(4000, HAL_PWR_USB | HAL_PWR_FULL), 100);
    CHECK_EQ(battery_percent_of(-1, HAL_PWR_USB | HAL_PWR_FULL), -1);
    /* A fault is not charging: no allowance. */
    CHECK_EQ(battery_percent_of(3820, HAL_PWR_USB | HAL_PWR_FAULT), 50);
}

static void test_bq25185(void)
{
    const unsigned U = HAL_PWR_USB, W = HAL_PWR_WIRELESS;
    /* HIGH HIGH: on battery, or done on outside power. */
    CHECK_EQ(bq25185_flags(true, true, false, false), 0);
    CHECK_EQ(bq25185_flags(true, true, true, false), U | HAL_PWR_FULL);
    CHECK_EQ(bq25185_flags(true, true, false, true), W | HAL_PWR_FULL);
    CHECK_EQ(bq25185_flags(true, true, true, true), U | W | HAL_PWR_FULL);
    /* HIGH LOW: charging. */
    CHECK_EQ(bq25185_flags(true, false, true, false), U | HAL_PWR_CHARGING);
    CHECK_EQ(bq25185_flags(true, false, false, true), W | HAL_PWR_CHARGING);
    CHECK_EQ(bq25185_flags(true, false, false, false), U | HAL_PWR_CHARGING); /* unseen input */
    /* LOW x: a fault, recoverable or latched. */
    CHECK_EQ(bq25185_flags(false, true, true, false), U | HAL_PWR_FAULT);
    CHECK_EQ(bq25185_flags(false, false, false, true), W | HAL_PWR_FAULT);
    CHECK_EQ(bq25185_flags(false, false, false, false), U | HAL_PWR_FAULT);
}

int main(void)
{
    test_curve();
    test_charging();
    test_bq25185();
    TEST_MAIN_END();
}
