/* test_dbi_lcd.c — the driver against a controller simulated from the datasheets: its
 * commands, waits, memory, scan directions and pixel formats. */
#include <string.h>

#include "dbi_lcd.h"
#include "test.h"

/* ---- The controller -------------------------------------------------------------------- */

static struct {
    int w, h;              /* its memory */
    bool cs, dc, sleeping, on, inverted, resetting;
    unsigned now, reset_at, sleep_at; /* ms */
    uint8_t cmd, madctl, colmod;
    uint8_t arg[256];
    int nargs, x0, x1, y0, y1, x, y, commands;
    uint8_t px[8]; /* a pixel's bytes coming in */
    int npx;
    uint32_t mem[480][320]; /* 0xRRGGBB as it would look on glass wired RGB, not mirrored */
} c;

static void store(uint32_t rgb)
{
    int col = c.x, page = c.y;
    if (c.madctl & 0x20) { /* MV: the address counters are swapped */
        col = c.y;
        page = c.x;
    }
    if (c.madctl & 0x40) {
        col = c.w - 1 - col;
    }
    if (c.madctl & 0x80) {
        page = c.h - 1 - page;
    }
    CHECK(col >= 0 && col < c.w && page >= 0 && page < c.h);
    if (c.madctl & 0x08) {
        rgb = (rgb & 0xFF) << 16 | (rgb & 0xFF00) | rgb >> 16;
    }
    if (col >= 0 && col < c.w && page >= 0 && page < c.h) {
        c.mem[page][col] = rgb;
    }
    if (++c.x > c.x1) {
        c.x = c.x0;
        c.y = c.y == c.y1 ? c.y0 : c.y + 1;
    }
}

static uint32_t bits111(int v)
{
    return (v & 4 ? 0xFF0000u : 0) | (v & 2 ? 0xFF00u : 0) | (v & 1 ? 0xFFu : 0);
}

static void data_byte(uint8_t b)
{
    if (c.cmd != 0x2C) {
        CHECK(c.nargs < 256);
        c.arg[c.nargs++ & 255] = b;
        if (c.cmd == 0x2A && c.nargs == 4) {
            c.x0 = c.arg[0] << 8 | c.arg[1];
            c.x1 = c.arg[2] << 8 | c.arg[3];
        } else if (c.cmd == 0x2B && c.nargs == 4) {
            c.y0 = c.arg[0] << 8 | c.arg[1];
            c.y1 = c.arg[2] << 8 | c.arg[3];
        } else if (c.cmd == 0x36) {
            c.madctl = b;
        } else if (c.cmd == 0x3A) {
            c.colmod = b;
        }
        return;
    }
    c.px[c.npx++] = b;
    if ((c.colmod & 7) == 1) {
        store(bits111(b >> 3));
        store(bits111(b));
        c.npx = 0;
    } else if ((c.colmod & 7) == 5 && c.npx == 2) {
        int v = c.px[0] << 8 | c.px[1];
        store((uint32_t)(v >> 11) * 255 / 31 << 16 | (uint32_t)(v >> 5 & 63) * 255 / 63 << 8 |
              (uint32_t)(v & 31) * 255 / 31);
        c.npx = 0;
    } else if ((c.colmod & 7) == 6 && c.npx == 3) {
        store((uint32_t)(c.px[0] >> 2) * 255 / 63 << 16 | (uint32_t)(c.px[1] >> 2) * 255 / 63 << 8 |
              (uint32_t)(c.px[2] >> 2) * 255 / 63);
        c.npx = 0;
    }
}

static void bus_select(void *ctx, bool on)
{
    (void)ctx;
    c.cs = on;
}

static void bus_data(void *ctx, bool data)
{
    (void)ctx;
    c.dc = data;
}

static void bus_send(void *ctx, const uint8_t *b, size_t n)
{
    (void)ctx;
    CHECK(c.cs && !c.resetting);
    if (c.dc) {
        for (size_t i = 0; i < n; i++) {
            data_byte(b[i]);
        }
        return;
    }
    CHECK_EQ(n, 1);
    c.cmd = b[0];
    c.nargs = c.npx = 0;
    c.commands++;
    CHECK(c.now - c.reset_at >= 5);
    switch (b[0]) {
    case 0x01:
        c.reset_at = c.now;
        c.sleeping = true;
        c.on = c.inverted = false;
        c.madctl = 0;
        break;
    case 0x10:
        CHECK(!c.sleeping && c.now - c.sleep_at >= 120);
        c.sleeping = true;
        c.sleep_at = c.now;
        break;
    case 0x11:
        CHECK(c.sleeping && c.now - c.sleep_at >= 120 && c.now - c.reset_at >= 120);
        c.sleeping = false;
        c.sleep_at = c.now;
        break;
    case 0x20:
    case 0x21:
        c.inverted = b[0] & 1;
        break;
    case 0x28:
    case 0x29:
        c.on = b[0] & 1;
        break;
    case 0x2C:
        c.x = c.x0;
        c.y = c.y0;
        break;
    default:
        break;
    }
}

static void bus_wait(void *ctx, unsigned ms)
{
    (void)ctx;
    c.now += ms;
}

static void bus_reset(void *ctx, bool on)
{
    (void)ctx;
    c.resetting = on;
    if (!on) {
        c.reset_at = c.now;
        c.sleeping = true;
        c.on = c.inverted = false;
        c.madctl = 0;
        c.colmod = 0x66;
    }
}

static const dbi_bus_t k_bus = {NULL, bus_select, bus_data, bus_send, bus_wait, bus_reset};
static const dbi_bus_t k_bus_noreset = {NULL, bus_select, bus_data, bus_send, bus_wait, NULL};

static void power_on(int w, int h)
{
    memset(&c, 0, sizeof(c));
    c.w = w;
    c.h = h;
    c.sleeping = true;
    c.now = 1000;
    for (int y = 0; y < 480; y++) {
        for (int x = 0; x < 320; x++) {
            c.mem[y][x] = 0x123456; /* chance */
        }
    }
}

/* One pixel at (x, y) of the picture. */
static void dot(dbi_lcd_t *l, int x, int y, uint32_t rgb)
{
    uint32_t two[2] = {rgb, rgb};
    uint8_t b[8];
    int w = l->format == DBI_RGB111 ? 2 : 1;
    CHECK(dbi_lcd_begin(l, x, y, x + w - 1, y));
    dbi_lcd_pixels(l, b, dbi_lcd_pack(l, two, w, b));
    dbi_lcd_end(l);
    CHECK(!c.cs);
}

static void test_start(void)
{
    dbi_lcd_t l = {.bus = &k_bus, .chip = DBI_ILI9341, .bgr = true, .mirror = true};
    power_on(240, 320);
    CHECK(dbi_lcd_init(&l));
    CHECK(!c.sleeping && !c.on && !c.inverted); /* nothing shown until asked */
    CHECK_EQ(c.madctl, 0x48);                   /* what ILI9341 modules want */
    CHECK_EQ(c.colmod, 0x55);
    CHECK(dbi_lcd_width(&l) == 240 && dbi_lcd_height(&l) == 320);
    dbi_lcd_on(&l, true);
    CHECK(c.on);
    dbi_lcd_sleep(&l);
    CHECK(c.sleeping);
    dbi_lcd_wake(&l);
    CHECK(!c.sleeping);
    dbi_lcd_sleep(&l); /* at once: the 120 ms were waited */
    dbi_lcd_on(&l, false);
    CHECK(!c.on);

    static const uint8_t extra[] = {0xC5, 2, 0x3E, 0x28, 0x13, 0, 0x26, 1, 0x01};
    dbi_lcd_t s = {.bus = &k_bus_noreset,
                   .chip = DBI_ST7789,
                   .invert = true,
                   .extra = extra,
                   .extra_n = sizeof(extra)};
    power_on(240, 320);
    CHECK(dbi_lcd_init(&s));
    CHECK(c.inverted && c.madctl == 0);
    CHECK(c.cmd == 0x26 && c.nargs == 1 && c.arg[0] == 0x01);
    CHECK_EQ(c.commands, 5 + 3);
}

static void test_bad(void)
{
    power_on(240, 320);
    dbi_lcd_t ok = {.bus = &k_bus, .chip = DBI_ILI9341}, l;
#define BAD(...)                                                                                   \
    l = ok;                                                                                        \
    __VA_ARGS__;                                                                                   \
    CHECK(!dbi_lcd_init(&l))
    BAD(l.bus = NULL);
    BAD(l.chip = 9);
    BAD(l.rot = 4);
    BAD(l.format = DBI_RGB111);
    BAD(l.chip = DBI_ILI9488); /* and 16 bits a pixel */
    BAD(l.w = 241);
    BAD(l.w = 200; l.x_off = 41);
    BAD(l.y_off = 1);
    BAD(l.extra = (const uint8_t *)"\xC5\x02\x00"; l.extra_n = 3);
    BAD(l.extra = (const uint8_t *)"\xC5"; l.extra_n = 1);
    CHECK_EQ(c.commands, 0);
    CHECK(dbi_lcd_init(&ok));
    int before = c.commands;
    CHECK(!dbi_lcd_begin(&ok, 0, 0, 240, 0));
    CHECK(!dbi_lcd_begin(&ok, 0, 0, 0, 320));
    CHECK(!dbi_lcd_begin(&ok, -1, 0, 0, 0));
    CHECK(!dbi_lcd_begin(&ok, 5, 0, 4, 0));
    CHECK_EQ(c.commands, before);
}

/* The four corners, each way up, on the whole panel and on a smaller one with an offset. */
static void test_rotation(void)
{
    for (int small = 0; small < 2; small++) {
        for (int rot = 0; rot < 4; rot++) {
            dbi_lcd_t l = {.bus = &k_bus, .chip = DBI_ST7789, .rot = (uint8_t)rot};
            if (small) {
                l.w = 135;
                l.h = 240;
                l.x_off = 52;
                l.y_off = 30; /* not in the middle: each edge is told apart */
            }
            power_on(240, 320);
            CHECK(dbi_lcd_init(&l));
            int pw = small ? 135 : 240, ph = small ? 240 : 320, ox = l.x_off, oy = l.y_off;
            int w = dbi_lcd_width(&l), h = dbi_lcd_height(&l);
            CHECK_EQ(w, rot & 1 ? ph : pw);
            CHECK_EQ(h, rot & 1 ? pw : ph);
            dot(&l, 0, 0, 0xFF0000);
            dot(&l, w - 1, 0, 0x00FF00);
            dot(&l, 0, h - 1, 0x0000FF);
            /* The panel's corners, clockwise from its top left; the picture's top left is on
             * corner `rot`, its top right on the next, its bottom left on the one before. */
            int cx[] = {ox, ox + pw - 1, ox + pw - 1, ox}, cy[] = {oy, oy, oy + ph - 1, oy + ph - 1};
            CHECK_EQ(c.mem[cy[rot]][cx[rot]], 0xFF0000);
            CHECK_EQ(c.mem[cy[(rot + 1) & 3]][cx[(rot + 1) & 3]], 0x00FF00);
            CHECK_EQ(c.mem[cy[(rot + 3) & 3]][cx[(rot + 3) & 3]], 0x0000FF);
        }
    }
    /* Mirrored glass: the memory's columns run the other way, however it is turned. */
    for (int rot = 0; rot < 4; rot++) {
        dbi_lcd_t l = {.bus = &k_bus, .chip = DBI_ILI9341, .rot = (uint8_t)rot, .mirror = true};
        power_on(240, 320);
        CHECK(dbi_lcd_init(&l));
        dot(&l, 0, 0, 0xFF0000);
        int cx[] = {0, 239, 239, 0}, cy[] = {0, 0, 319, 319};
        CHECK_EQ(c.mem[cy[rot]][239 - cx[rot]], 0xFF0000);
    }
}

static void test_pixels(void)
{
    static const struct {
        uint8_t chip, format;
    } k[] = {{DBI_ILI9341, DBI_RGB565}, {DBI_ST7789, DBI_RGB666}, {DBI_ILI9488, DBI_RGB666},
             {DBI_ILI9488, DBI_RGB111}};
    for (int i = 0; i < 4; i++) {
        for (int bgr = 0; bgr < 2; bgr++) {
            dbi_lcd_t l = {.bus = &k_bus, .chip = k[i].chip, .format = k[i].format, .bgr = bgr};
            power_on(k[i].chip == DBI_ILI9488 ? 320 : 240, k[i].chip == DBI_ILI9488 ? 480 : 320);
            CHECK(dbi_lcd_init(&l));
            /* 4 x 2 at (10, 20): the 8 colors, from a framebuffer with two in a byte */
            static const uint8_t fb[] = {0x10, 0x32, 0x54, 0x76};
            static const uint8_t same[16] = {0, 1, 2, 3, 4, 5, 6, 7, 7, 7, 7, 7, 7, 7, 7, 7};
            uint8_t out[64], out2[64];
            size_t n = dbi_lcd_pack_nibbles(&l, fb, 8, same, out);
            CHECK_EQ(n, dbi_lcd_bytes(&l, 8));
            uint32_t rgb[8];
            for (int v = 0; v < 8; v++) {
                rgb[v] = bits111(v);
            }
            CHECK_EQ(dbi_lcd_pack(&l, rgb, 8, out2), n);
            for (int v = 0; l.format == DBI_RGB666 && v < (int)n; v++) {
                out[v] &= 0xFC; /* the low two bits are nothing */
            }
            CHECK(!memcmp(out, out2, n));
            CHECK(dbi_lcd_begin(&l, 10, 20, 13, 21));
            dbi_lcd_pixels(&l, out, n / 2); /* in two goes */
            dbi_lcd_pixels(&l, out + n / 2, n - n / 2);
            dbi_lcd_end(&l);
            for (int v = 0; v < 8; v++) {
                int want = bgr ? (v & 2) | (v & 1) << 2 | v >> 2 : v;
                CHECK_EQ(c.mem[20 + v / 4][10 + v % 4], bits111(want));
            }
            CHECK_EQ(c.mem[20][14], 0x123456);
            CHECK_EQ(c.mem[22][10], 0x123456);
        }
    }
    /* Grey levels, rounded down to what the format has. */
    dbi_lcd_t l = {.bus = &k_bus, .chip = DBI_ILI9341};
    uint32_t grey = 0x8A8A8A;
    uint8_t b[4];
    dbi_lcd_pack(&l, &grey, 1, b);
    CHECK(b[0] == 0x8C && b[1] == 0x51); /* 10001 100010 10001 */
    l.format = DBI_RGB666;
    dbi_lcd_pack(&l, &grey, 1, b);
    CHECK(b[0] == 0x88 && b[1] == 0x88 && b[2] == 0x88);

    /* Two pixels share a byte: both or none. */
    dbi_lcd_t e = {.bus = &k_bus, .chip = DBI_ILI9488, .format = DBI_RGB111};
    power_on(320, 480);
    CHECK(dbi_lcd_init(&e));
    CHECK_EQ(c.colmod, 0x11);
    CHECK(!dbi_lcd_begin(&e, 1, 0, 2, 0) && !dbi_lcd_begin(&e, 0, 0, 2, 0));
    CHECK(dbi_lcd_begin(&e, 318, 479, 319, 479));
    dbi_lcd_end(&e);
    /* A map: anything but white is black. */
    static const uint8_t mono[16] = {0, 0, 0, 0, 0, 0, 0, 7};
    static const uint8_t two[] = {0x73, 0x37};
    dbi_lcd_pack_nibbles(&e, two, 4, mono, b);
    CHECK(b[0] == 0x07 && b[1] == 0x38);
}

int main(void)
{
    test_start();
    test_bad();
    test_rotation();
    test_pixels();
    TEST_MAIN_END();
}
