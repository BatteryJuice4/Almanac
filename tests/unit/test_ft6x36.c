/* test_ft6x36.c — the driver against a chip simulated from the register map. */
#include <string.h>

#include "ft6x36.h"
#include "test.h"

static uint8_t s_reg[256];
static bool s_there = true;
static int s_writes;

static int xfer(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    (void)ctx;
    if (!s_there || addr != FT6X36_ADDR) {
        return -1;
    }
    CHECK(ntx >= 1);
    for (size_t i = 1; i < ntx; i++) {
        s_reg[(uint8_t)(tx[0] + i - 1)] = tx[i];
        s_writes++;
    }
    for (size_t i = 0; i < nrx; i++) {
        rx[i] = s_reg[(uint8_t)(tx[0] + i)];
    }
    return 0;
}

static const ft6x36_bus_t k_bus = {NULL, xfer};

static void touch(int i, int event, int id, int x, int y)
{
    uint8_t *p = &s_reg[3 + i * 6];
    p[0] = (uint8_t)(event << 6 | 0x30 | x >> 8); /* bits 4 and 5: reserved, anything */
    p[1] = (uint8_t)x;
    p[2] = (uint8_t)(id << 4 | y >> 8);
    p[3] = (uint8_t)y;
}

int main(void)
{
    /* As after a reset (the note's defaults). */
    memset(s_reg, 0xFF, 0x20);
    s_reg[0x00] = 0x44;
    s_reg[0x80] = 0x80;
    s_reg[0x86] = 0;
    s_reg[0xA3] = 0x36;
    s_reg[0xA4] = 1;
    s_reg[0xA6] = 0x12;
    ft6x36_t t = {.bus = &k_bus, .addr = FT6X36_ADDR, .w = 320, .h = 480};
    ft6x36_touch_t p[FT6X36_TOUCHES];
    CHECK_EQ(ft6x36_init(&t), FT6X36_OK);
    CHECK(t.chip == 0x36 && t.firmware == 0x12);
    CHECK(s_reg[0x00] == 0 && s_reg[0xA4] == 0 && s_reg[0x86] == 1 && s_reg[0x80] == 0x80);
    CHECK_EQ(s_writes, 3);
    t.threshold = 40;
    CHECK_EQ(ft6x36_init(&t), FT6X36_OK);
    CHECK_EQ(s_reg[0x80], 40);

    CHECK_EQ(ft6x36_read(&t, p), 0); /* 0xFF everywhere: not two touches */
    s_reg[2] = 0xF1;                 /* the high half is reserved */
    touch(0, 0, 0, 319, 479);
    CHECK_EQ(ft6x36_read(&t, p), 1);
    CHECK(p[0].x == 319 && p[0].y == 479 && p[0].id == 0 && p[0].first);
    touch(0, 2, 0, 300, 257);
    touch(1, 0, 1, 5, 6);
    CHECK_EQ(ft6x36_read(&t, p), 1);
    CHECK(!p[0].first);
    s_reg[2] = 2;
    CHECK_EQ(ft6x36_read(&t, p), 2);
    CHECK(p[0].x == 300 && p[0].y == 257 && p[1].x == 5 && p[1].y == 6 && p[1].id == 1);
    touch(0, 1, 0, 300, 257); /* the first one lifts: the other stays */
    CHECK_EQ(ft6x36_read(&t, p), 1);
    CHECK(p[0].id == 1 && p[0].x == 5);
    touch(1, 3, 1, 5, 6);
    CHECK_EQ(ft6x36_read(&t, p), 0);

    /* Turned a quarter: 480 x 320. */
    t.swap_xy = t.flip_x = true;
    t.w = 480;
    t.h = 320;
    s_reg[2] = 1;
    touch(0, 2, 0, 10, 20);
    CHECK_EQ(ft6x36_read(&t, p), 1);
    CHECK(p[0].x == 459 && p[0].y == 10);
    t.flip_x = false;
    t.flip_y = true;
    CHECK_EQ(ft6x36_read(&t, p), 1);
    CHECK(p[0].x == 20 && p[0].y == 309);
    touch(0, 2, 0, 4095, 4095); /* beyond the edge stays on the picture */
    CHECK_EQ(ft6x36_read(&t, p), 1);
    CHECK(p[0].x == 479 && p[0].y == 0);
    t.flip_y = false;
    CHECK_EQ(ft6x36_read(&t, p), 1);
    CHECK_EQ(p[0].y, 319);

    s_there = false;
    CHECK_EQ(ft6x36_read(&t, p), FT6X36_E_BUS);
    CHECK_EQ(ft6x36_init(&t), FT6X36_E_BUS);
    TEST_MAIN_END();
}
