/*
 * test_color.c — the parts for color TFT modules (drivers/lcd_mipi_spi.c, touch_ft6x36.c) on
 * the PC port, with a display controller and a touch chip simulated here from what goes over
 * their buses. Built for two devices: tests/port/device_color/pins.h.
 */
#include <string.h>

#include "boot.h"
#include "drivers/drv.h"
#include "hal.h"
#include "os/evt.h"
#include "pins.h"
#include "port.h"
#include "port_fake.h"
#include "unit/test.h"

extern const drv_t drv_touch_ft6x36, drv_lcd_mipi_spi;

/* ---- The controller: the picture as the OS counts it (its turning is the driver's test) --- */

#define W (TEST_PANEL == 1 ? 240 : 480)
#define H 320

static struct {
    uint8_t cmd, arg[8], half;
    int n, x0, x1, y0, y1, x, y;
    bool on, sleeping, bad;
    volatile unsigned pixels;
    uint8_t mem[H][W]; /* ui/color.h's colors; 9: never written */
} c;

static void pixel(int v)
{
    if (c.y >= H || c.x >= W) {
        c.bad = true;
        return;
    }
    c.mem[c.y][c.x] = (uint8_t)v;
    c.pixels++;
    if (++c.x > c.x1) {
        c.x = c.x0;
        c.y++;
    }
}

static void spi(int unit, const uint8_t *b, size_t n)
{
    if (unit != LCD_SPI_INST || fake_pin_is(PIN_LCD_CS)) {
        c.bad = true;
        return;
    }
    if (!fake_pin_is(PIN_LCD_DC)) {
        c.cmd = b[0];
        c.n = 0;
        c.on = c.cmd == 0x29 || (c.on && c.cmd != 0x28);
        c.sleeping = c.cmd == 0x10 || (c.sleeping && c.cmd != 0x11);
        if (c.cmd == 0x2C) {
            c.x = c.x0;
            c.y = c.y0;
        }
        return;
    }
    for (size_t i = 0; i < n; i++) {
        if (c.cmd != 0x2C) {
            c.arg[c.n++ & 7] = b[i];
            if (c.n == 4 && c.cmd == 0x2A) {
                c.x0 = c.arg[0] << 8 | c.arg[1];
                c.x1 = c.arg[2] << 8 | c.arg[3];
            } else if (c.n == 4 && c.cmd == 0x2B) {
                c.y0 = c.arg[0] << 8 | c.arg[1];
                c.y1 = c.arg[2] << 8 | c.arg[3];
            }
        } else if (TEST_PANEL == 2) {
            pixel(b[i] >> 3);
            pixel(b[i] & 7);
        } else if (c.n++ & 1) {
            int v = c.half << 8 | b[i];
            pixel((v >> 11 ? 4 : 0) | ((v >> 5 & 63) ? 2 : 0) | ((v & 31) ? 1 : 0));
        } else {
            c.half = b[i];
        }
    }
}

/* ---- The touch chip ---------------------------------------------------------------------- */

static uint8_t s_ft[256];
static bool s_ft_there;

static int ft6x36(const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    if (!s_ft_there) {
        return -1;
    }
    for (size_t i = 1; i < ntx; i++) {
        s_ft[tx[0] + i - 1] = tx[i];
    }
    for (size_t i = 0; i < nrx; i++) {
        rx[i] = s_ft[tx[0] + i];
    }
    return 0;
}

static void finger(int i, int event, int id, int x, int y)
{
    s_ft[3 + i * 6] = (uint8_t)(event << 6 | x >> 8);
    s_ft[4 + i * 6] = (uint8_t)x;
    s_ft[5 + i * 6] = (uint8_t)(id << 4 | y >> 8);
    s_ft[6 + i * 6] = (uint8_t)y;
}

static void fingers(int n)
{
    s_ft[2] = (uint8_t)n;
    fake_pin_drive(PIN_TOUCH_PENIRQ, n ? FAKE_LOW : FAKE_HIGH);
}

static bool next(evt_type_t type, evt_t *e)
{
    uint64_t end = hal_time_ms() + 2000;
    while (hal_time_ms() < end) {
        evt_get(e, 20);
        if (e->type == type) {
            return true;
        }
    }
    fprintf(stderr, "no event %d came\n", (int)type);
    return false;
}

/* ---- Tests ------------------------------------------------------------------------------- */

static uint8_t s_fb[H * W / 2];

static void put(int x, int y, int v)
{
    uint8_t *p = &s_fb[(y * W + x) / 2];
    *p = (uint8_t)(x & 1 ? (*p & 0x0F) | v << 4 : (*p & 0xF0) | v);
}

static void settle(void)
{
    unsigned was;
    do {
        was = c.pixels;
        port_sleep_ms(30);
    } while (was != c.pixels);
}

/* Every pixel against the framebuffer. */
static int wrong(bool color)
{
    int n = 0;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            int v = s_fb[(y * W + x) / 2] >> (x & 1 ? 4 : 0) & 7;
            n += c.mem[y][x] != (color || v == 7 ? v : 0);
        }
    }
    return n;
}

static void test_display(void)
{
    memset(c.mem, 9, sizeof(c.mem));
    c.sleeping = true;
    const hal_lcd_info_t *l = hal_lcd_info();
    CHECK(l->width == W && l->height == H && l->color && !l->turned);
    CHECK(hal_lcd_init() && hal_lcd_present());
    CHECK(c.on && !c.sleeping && !c.bad);
    memset(s_fb, 0x77, sizeof(s_fb));
    CHECK_EQ(wrong(false), 0); /* white, not what the memory held */

    c.pixels = 0;
    hal_lcd_flush(s_fb, 0, H - 1); /* nothing new, nothing sent */
    settle();
    CHECK_EQ(c.pixels, 0);
    put(11, 5, 0);
    put(40, 6, 4);
    hal_lcd_flush(s_fb, 0, H - 1);
    settle();
    CHECK_EQ(c.pixels, (41 - 10 + 1) * 2); /* both rows, as wide as both changes */
    CHECK_EQ(wrong(false), 0);             /* red is black in mono */

    c.pixels = 0;
    hal_lcd_set_mode(HAL_LCD_MODE_COLOR);
    settle();
    CHECK_EQ(c.pixels, W * H);
    CHECK_EQ(wrong(true), 0);
    for (int k = 0; k < 5; k++) { /* pictures faster than they go out */
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                put(x, y, (x / 7 + y / 5 * k) & 7);
            }
        }
        hal_lcd_flush(s_fb, 0, H - 1);
    }
    put(W - 1, H - 1, 1);
    hal_lcd_flush(s_fb, H - 1, H + 50); /* never past the end */
    settle();
    CHECK_EQ(wrong(true), 0);

    hal_power_doze(true);
    CHECK(!c.on && c.sleeping);
    c.pixels = 0;
    put(0, 0, 5);
    hal_lcd_flush(s_fb, 0, 0); /* asleep: nothing */
    hal_lcd_set_mode(HAL_LCD_MODE_MONO);
    settle();
    CHECK_EQ(c.pixels, 0);
    hal_power_doze(false);
    CHECK(c.on && !c.sleeping);
    hal_lcd_flush(s_fb, 0, 0);
    settle();
    CHECK_EQ(wrong(false), 0);
    CHECK(!c.bad);
    CHECK(fake_pin_is(PIN_LCD_CS));
}

static void test_touch(void)
{
    evt_t e;
    CHECK(!hal_touch_needs_cal());
    CHECK(s_ft[0xA4] == 0 && s_ft[0x86] == 1);
    for (int round = 0; round < 2; round++) {
        finger(0, 0, 0, 100, 30);
        fingers(1);
        CHECK(next(EVT_PEN_DOWN, &e));
        CHECK_EQ(e.pen.x, TEST_PANEL == 1 ? 100 : 30);
        CHECK_EQ(e.pen.y, TEST_PANEL == 1 ? 30 : H - 1 - 100);
        finger(1, 0, 1, 5, 5); /* a second finger isn't the pen */
        finger(0, 2, 0, 110, 30);
        fingers(2);
        CHECK(next(EVT_PEN_MOVE, &e));
        CHECK_EQ(TEST_PANEL == 1 ? e.pen.x : H - 1 - e.pen.y, 110);
        finger(0, 1, 0, 110, 30); /* the first one lifts */
        CHECK(next(EVT_PEN_UP, &e));
        CHECK_EQ(TEST_PANEL == 1 ? e.pen.x : H - 1 - e.pen.y, 110);
        port_sleep_ms(50);
        fingers(0);
        port_sleep_ms(50);
        evt_get(&e, 0);
        CHECK_EQ(e.type, EVT_NIL); /* and the second one did nothing by itself */
    }
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    fake_board_start();
    fake_pin_drive(PIN_TOUCH_PENIRQ, FAKE_HIGH);
    g_fake_spi = spi;
    g_fake_i2c = ft6x36;
    g_fake_i2c_addr = I2C_ADDR_FT6X36;
    s_ft_there = true;
    s_ft[0xA3] = 0x36;
    evt_init();
    hal_common_init();
    drv_start_all();
    CHECK(drv_present(&drv_touch_ft6x36));
    CHECK(hal_features() & HAL_FEAT(PDA_FEAT_TOUCH));
    test_display();
    test_touch();
    fflush(stdout);
    if (g_test_failures) {
        fprintf(stderr, "%d failure(s)\n", g_test_failures);
    } else {
        printf("ok\n");
    }
    fflush(stdout);
    _Exit(g_test_failures != 0); /* the parts' tasks never end */
}
