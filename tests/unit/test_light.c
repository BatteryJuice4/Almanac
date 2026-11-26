/*
 * test_light.c — the brightness wheel's filter (drivers/wheel.h).
 */
#include "drivers/wheel.h"
#include "test.h"

#define V 3300

static int mv_of(int permille)
{
    return permille * V / 1000;
}

int main(void)
{
    wheel_t w;
    wheel_reset(&w);
    CHECK_EQ(wheel_update(&w, mv_of(500), V), 50); /* first reading taken as is */
    /* Dead bands at both ends. */
    wheel_reset(&w);
    CHECK_EQ(wheel_update(&w, 0, V), 0);
    wheel_reset(&w);
    CHECK_EQ(wheel_update(&w, mv_of(25), V), 0);
    wheel_reset(&w);
    CHECK_EQ(wheel_update(&w, V, V), 100);
    wheel_reset(&w);
    CHECK_EQ(wheel_update(&w, mv_of(975), V), 100);
    wheel_reset(&w);
    CHECK_EQ(wheel_update(&w, V + 50, V), 100); /* above the supply: clamped */
    /* Small wobbles are ignored, real moves are not. */
    wheel_reset(&w);
    int l = wheel_update(&w, mv_of(400), V);
    CHECK_EQ(wheel_update(&w, mv_of(408), V), l);
    CHECK_EQ(wheel_update(&w, mv_of(392), V), l);
    CHECK_EQ(wheel_update(&w, mv_of(412), V), l);
    CHECK(wheel_update(&w, mv_of(414), V) > l);
    l = wheel_update(&w, mv_of(414), V);
    CHECK(wheel_update(&w, mv_of(400), V) < l);
    /* The stops are reached even within the hysteresis of the last position. */
    wheel_reset(&w);
    wheel_update(&w, mv_of(8), V);
    CHECK_EQ(wheel_update(&w, 0, V), 0);
    wheel_reset(&w);
    wheel_update(&w, mv_of(990), V);
    CHECK_EQ(wheel_update(&w, V, V), 100);
    /* Never goes down as the wheel goes up (fresh filter each time). */
    int last = 0;
    for (int p = 0; p <= 1000; p++) {
        wheel_reset(&w);
        int v = wheel_update(&w, mv_of(p), V);
        CHECK(v >= last && v <= 100);
        last = v;
    }
    TEST_MAIN_END();
}
