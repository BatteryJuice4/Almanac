/* test_evt.c — event queue: FIFO order, overflow, blocking get, key names. */
#include "os/evt.h"
#include "test.h"

extern uint64_t g_fake_time_ms;
extern int g_fake_wait_calls;

int main(void)
{
    evt_init();
    CHECK_EQ(evt_pending(), 0);

    /* FIFO order and payloads. */
    CHECK(evt_post_pen(EVT_PEN_DOWN, 10, 20));
    CHECK(evt_post_pen(EVT_PEN_MOVE, 11, 21));
    CHECK(evt_post_key(EVT_KEY_DOWN, KEY_APP3));
    CHECK_EQ(evt_pending(), 3);

    evt_t e;
    CHECK(evt_poll(&e));
    CHECK_EQ(e.type, EVT_PEN_DOWN);
    CHECK_EQ(e.pen.x, 10);
    CHECK_EQ(e.pen.y, 20);
    CHECK(evt_poll(&e));
    CHECK_EQ(e.type, EVT_PEN_MOVE);
    CHECK(evt_poll(&e));
    CHECK_EQ(e.type, EVT_KEY_DOWN);
    CHECK_EQ(e.key.code, KEY_APP3);
    CHECK(!evt_poll(&e));

    /* Overflow: the queue holds exactly EVT_QUEUE_LEN events, then rejects. */
    for (int i = 0; i < EVT_QUEUE_LEN; i++) {
        CHECK(evt_post_pen(EVT_PEN_MOVE, i, i));
    }
    CHECK(!evt_post_simple(EVT_NIL));
    CHECK_EQ(evt_overflows(), 1);
    for (int i = 0; i < EVT_QUEUE_LEN; i++) {
        CHECK(evt_poll(&e));
        CHECK_EQ(e.pen.x, i);
    }
    CHECK_EQ(evt_pending(), 0);

    /* Blocking get on an empty queue waits once, then returns nil. */
    g_fake_time_ms = 1000;
    g_fake_wait_calls = 0;
    evt_get(&e, 250);
    CHECK_EQ(g_fake_wait_calls, 1);
    CHECK_EQ(e.type, EVT_NIL);
    CHECK_EQ(e.time_ms, 1250);

    /* Blocking get with a pending event does not wait. */
    evt_post_simple(EVT_APP_STOP);
    evt_get(&e, -1);
    CHECK_EQ(g_fake_wait_calls, 1);
    CHECK_EQ(e.type, EVT_APP_STOP);

    /* Names. */
    CHECK_EQ(evt_key_from_name("APP2"), KEY_APP2);
    CHECK_EQ(evt_key_from_name("right"), KEY_RIGHT);
    CHECK_EQ(evt_key_from_name("bogus"), KEY_NONE);
    for (int k = 1; k < KEY_COUNT; k++) {
        CHECK_EQ(evt_key_from_name(evt_key_name((evt_key_t)k)), k);
    }

    TEST_MAIN_END();
}
