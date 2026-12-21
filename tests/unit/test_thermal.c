/* test_thermal.c — the thermal camera (docs/thermal.md): the link's payloads
 * (os/therm_proto.c), the PDA's session (os/thermal.c) talking to the module's own code
 * (modules/thermal/src/thermod.c): HELLO again until INFO, frames in parts with an ACK for
 * each, the rate, a lost ACK costing one frame, damaged parts, a missing sensor, bad
 * requests; and the PNG writer (os/png_write.c), its file read back and checked. */
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/crc32.h"
#include "os/fs.h"
#include "os/inflate.h"
#include "os/png_write.h"
#include "os/therm_proto.h"
#include "os/thermal.h"
#include "os/part.h"
#include "test.h"
#include "test_data.h"
#include "thermod.h"

int fake_exp_uart_feed(const uint8_t *data, int len);
int fake_exp_uart_sent(uint8_t *buf, int cap);

/* ---- The link ---------------------------------------------------------------------------- */

static void test_proto(void)
{
    therm_info_t in = {1, 32, 24, 55, "MLX90640BAA", "fw 1.2"}, out;
    uint8_t p[CAM_PAYLOAD_MAX];
    int n = therm_pack_info(&in, p);
    CHECK(therm_unpack_info(p, n, &out));
    CHECK_EQ(out.fov, 55);
    CHECK(!strcmp(out.sensor, "MLX90640BAA"));
    CHECK(!strcmp(out.firmware, "fw 1.2"));
    CHECK(!therm_unpack_info(p, n - 1, &out));

    int16_t t[THERM_ROWS_PART * THERM_W];
    for (int i = 0; i < THERM_ROWS_PART * THERM_W; i++) {
        t[i] = (int16_t)(i * 7 - 1000);
    }
    n = therm_pack_part(513, 12, THERM_ROWS_PART, -245, t, p);
    CHECK_EQ(n, THERM_FRAME_HDR + 2 * THERM_ROWS_PART * THERM_W);
    CHECK(n <= CAM_PAYLOAD_MAX);
    therm_part_t part;
    CHECK(therm_unpack_part(p, n, &part));
    CHECK_EQ(part.frame, 513);
    CHECK_EQ(part.y, 12);
    CHECK_EQ(part.ambient, -245);
    CHECK_EQ((int16_t)cam_get16(part.temp + 2 * 5), 35 - 1000);
    CHECK(!therm_unpack_part(p, n - 2, &part)); /* short */
    p[2] = 20;                                  /* rows past the bottom */
    CHECK(!therm_unpack_part(p, n, &part));

    CHECK_EQ(therm_centi(21.004f), 2100);
    CHECK_EQ(therm_centi(-0.005f), -1);
    CHECK_EQ(therm_centi(1000.0f), 32767);
    CHECK_EQ(therm_centi(-1000.0f), -32768);
    CHECK_EQ(therm_rate_ms(THERM_RATE_8), 125);
    CHECK_EQ(therm_rate_ms(THERM_RATE_HALF), 2000);
}

/* ---- Session and module ---------------------------------------------------------------- */

static thermod_t g_mod;
static uint32_t g_now;
static bool g_sensor_ok = true, g_sensor_on, g_ready_frame = true;
static int g_sensor_rate = -1;
static float g_emis;
static int g_events[4];
static int g_drop_next_ack;    /* ACKs from the PDA lost on the way */
static int g_garble_next_part; /* parts from the module damaged on the way */

static void mod_send(void *ctx, const uint8_t *f, int len)
{
    (void)ctx;
    uint8_t copy[CAM_FRAME_MAX];
    memcpy(copy, f, (size_t)len);
    if (g_garble_next_part > 0 && len > 7 && f[3] == THERM_FRAME) {
        g_garble_next_part--;
        copy[20] ^= 0x55; /* the CRC no longer matches */
    }
    CHECK_EQ(fake_exp_uart_feed(copy, len), len); /* never more than the PDA's buffer holds */
}

static bool mod_sensor(void *ctx, int rate)
{
    (void)ctx;
    if (rate < 0) {
        g_sensor_on = false;
        return true;
    }
    if (!g_sensor_ok) {
        return false;
    }
    g_sensor_on = true;
    g_sensor_rate = rate;
    return true;
}

/* A gradient: 20 °C at the top left to 20 + 0.1 * (x + y) °C. */
static bool mod_frame(void *ctx, float emissivity, float *to, float *ambient)
{
    (void)ctx;
    if (!g_ready_frame) {
        return false;
    }
    g_emis = emissivity;
    for (int y = 0; y < THERM_H; y++) {
        for (int x = 0; x < THERM_W; x++) {
            to[y * THERM_W + x] = 20.0f + 0.1f * (float)(x + y);
        }
    }
    *ambient = 30.5f;
    return true;
}

static void listener(thermal_ev_t ev)
{
    g_events[ev]++;
}

/* Moves bytes both ways until nothing is left. */
static void shuttle(void)
{
    uint8_t b[256];
    for (int round = 0; round < 50; round++) {
        int n = fake_exp_uart_sent(b, sizeof(b));
        if (n > 0) {
            if (g_drop_next_ack > 0 && b[3] == THERM_ACK) {
                g_drop_next_ack--;
            } else {
                thermod_rx(&g_mod, b, n, g_now);
            }
        }
        evt_t e = {.type = EVT_EXP};
        e.ctl.id = HAL_EXP_EV_UART;
        thermal_handle(&e);
        if (n <= 0) {
            uint8_t peek[1];
            if (fake_exp_uart_sent(peek, 0) == 0) {
                break;
            }
        }
    }
}

static void run(uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i++) {
        g_now++;
        thermod_poll(&g_mod, g_now);
        thermal_tick(g_now);
        shuttle();
    }
}

static const thermod_hw_t HW = {mod_send, mod_sensor, mod_frame, NULL};

static void test_session(void)
{
    static uint8_t mem[8 * 1024];
    printf("  thermal session: %u bytes of the app heap; module state %u bytes\n",
           (unsigned)thermal_mem_size(), (unsigned)sizeof(thermod_t));
    CHECK(thermal_mem_size() <= sizeof(mem));
    uint8_t sink[4096];
    fake_exp_uart_sent(sink, sizeof(sink));

    /* The module is not listening yet: the first HELLO is lost, the next one answered. */
    thermal_open(mem, sizeof(mem), listener, g_now);
    fake_exp_uart_sent(sink, sizeof(sink));
    thermod_init(&g_mod, &HW, "MLX90640BAA", 55, "t1");
    run(THERM_HELLO_MS - 10);
    CHECK(!thermal_ready());
    run(20);
    CHECK(thermal_ready());
    CHECK_EQ(g_events[THERMAL_EV_INFO], 1);
    CHECK_EQ(thermal_info()->fov, 55);
    CHECK(!strcmp(thermal_info()->sensor, "MLX90640BAA"));
    CHECK(thermal_frame(NULL, NULL) == NULL);
    run(THERM_HELLO_MS * 2); /* no more HELLOs once it answered */
    CHECK_EQ(g_events[THERMAL_EV_INFO], 1);

    /* Frames at 4 a second: whole and in order. */
    CHECK(!thermal_start(THERM_RATES, 95));
    CHECK(!thermal_start(THERM_RATE_4, 5));
    CHECK(thermal_start(THERM_RATE_4, 90));
    run(1000);
    CHECK(g_sensor_on);
    CHECK_EQ(g_sensor_rate, THERM_RATE_4);
    CHECK(g_emis > 0.89f && g_emis < 0.91f);
    CHECK(g_events[THERMAL_EV_FRAME] >= 4 && g_events[THERMAL_EV_FRAME] <= 5);
    int16_t amb;
    uint16_t no;
    const int16_t *f = thermal_frame(&amb, &no);
    CHECK(f != NULL);
    CHECK_EQ(amb, 3050);
    CHECK_EQ(f[0], 2000);
    CHECK_EQ(f[THERM_PIXELS - 1], 2000 + 10 * (31 + 23));
    CHECK_EQ(f[13 * THERM_W + 2], 2150); /* from the second part */
    CHECK_EQ(no, (uint16_t)(g_events[THERMAL_EV_FRAME] - 1));
    CHECK_EQ(thermal_dropped(), 0u);

    /* A lost ACK: that frame is given up (its second part never comes), the next is whole. */
    int before = g_events[THERMAL_EV_FRAME];
    g_drop_next_ack = 1;
    run(250 + THERM_ACK_MS + 300);
    CHECK_EQ(g_mod.given_up, 1u);
    CHECK(g_events[THERMAL_EV_FRAME] >= before + 1);
    CHECK_EQ(thermal_dropped(), 1u); /* the half frame was thrown away */

    /* A damaged part: dropped by its CRC, no ACK, the module gives the frame up. */
    before = g_events[THERMAL_EV_FRAME];
    g_garble_next_part = 1;
    run(250 + THERM_ACK_MS + 300);
    CHECK_EQ(g_mod.given_up, 2u);
    CHECK(g_events[THERMAL_EV_FRAME] >= before + 1);

    /* The sensor has nothing yet: nothing is sent, the frame comes when it is ready. */
    before = g_events[THERMAL_EV_FRAME];
    g_ready_frame = false;
    run(1000);
    CHECK_EQ(g_events[THERMAL_EV_FRAME], before);
    g_ready_frame = true;
    run(20);
    CHECK_EQ(g_events[THERMAL_EV_FRAME], before + 1);

    /* STOP: no more frames, the sensor off. */
    thermal_stop();
    run(20);
    before = g_events[THERMAL_EV_FRAME];
    run(1000);
    CHECK_EQ(g_events[THERMAL_EV_FRAME], before);
    CHECK(!g_sensor_on);

    /* A sensor that does not answer: ERROR. */
    g_sensor_ok = false;
    CHECK(thermal_start(THERM_RATE_2, 95));
    run(20);
    CHECK_EQ(g_events[THERMAL_EV_ERROR], 1);
    CHECK_EQ(thermal_error(), THERM_ERR_SENSOR);
    g_sensor_ok = true;
    CHECK(thermal_start(THERM_RATE_2, 95));
    CHECK_EQ(thermal_error(), 0);
    run(600);
    CHECK_EQ(g_events[THERMAL_EV_ERROR], 1);
    CHECK_EQ(g_sensor_rate, THERM_RATE_2);

    /* A request the module does not know. */
    uint8_t fr[16];
    int n = cam_frame(0x33, 9, NULL, 0, fr);
    thermod_rx(&g_mod, fr, n, g_now);
    shuttle();
    CHECK_EQ(g_events[THERMAL_EV_ERROR], 2);
    CHECK_EQ(thermal_error(), THERM_ERR_REQUEST);

    /* Closing sends STOP. */
    thermal_close();
    shuttle();
    run(10); /* the module still gets the bytes after the session is gone */
    fake_exp_uart_sent(sink, sizeof(sink));
    CHECK(!g_mod.running);
    CHECK(!thermal_ready());
}

/* ---- PNG ------------------------------------------------------------------------------- */

/* What row y holds: ctx is {width, colours, kind}; kind 0 counts, 1 has long runs, 2 is random. */
typedef struct {
    int w, n, kind;
} png_case_t;

static uint8_t png_pixel(const png_case_t *c, int x, int y)
{
    if (c->kind == 0) {
        return (uint8_t)((x + 3 * y) % c->n);
    }
    if (c->kind == 1) { /* a screen: blank, with a few lines and blocks */
        return (uint8_t)((y % 17 == 0 || (x > 40 && x < 90 && y > 20 && y < 60)) ? (y / 17) % c->n : 0);
    }
    uint32_t v = (uint32_t)(x * 2654435761u) ^ (uint32_t)(y * 40503u);
    v ^= v >> 13;
    return (uint8_t)(v % (uint32_t)c->n);
}

static void png_row(void *ctx, int y, uint8_t *row)
{
    const png_case_t *c = ctx;
    for (int x = 0; x < c->w; x++) {
        row[x] = png_pixel(c, x, y);
    }
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

typedef struct {
    const uint8_t *p;
    int n, at;
} mem_in_t;

static int mem_read(void *ctx, uint8_t *buf, int cap)
{
    mem_in_t *m = ctx;
    int k = m->n - m->at < cap ? m->n - m->at : cap;
    memcpy(buf, m->p + m->at, (size_t)k);
    m->at += k;
    return k;
}

typedef struct {
    uint8_t *p;
    int n, cap;
} mem_out_t;

static int mem_write(void *ctx, const uint8_t *data, int n)
{
    mem_out_t *m = ctx;
    if (m->n + n > m->cap) {
        return -1;
    }
    memcpy(m->p + m->n, data, (size_t)n);
    m->n += n;
    return 0;
}

/* Reads the file back: chunks and their CRCs, the header, the zlib stream through our own
 * inflate, its Adler-32, and every pixel. Returns the file's size. */
static int check_png(const char *path, const png_case_t *c, int h, bool want_text)
{
    static uint8_t buf[300 * 1024], z[300 * 1024], raw[400 * 1024];
    static inflate_t inf;
    int fd = hal_fs_open(path, HAL_FS_READ);
    CHECK(fd >= 0);
    int len = hal_fs_read(fd, buf, sizeof(buf));
    hal_fs_close(fd);
    CHECK(len > 8 && !memcmp(buf, "\x89PNG\r\n\x1a\n", 8));
    int zn = 0, chunks = 0, depth = 0;
    bool text = false;
    for (int i = 8; i + 12 <= len;) {
        uint32_t n = be32(buf + i);
        const uint8_t *type = buf + i + 4;
        CHECK_EQ(crc32_update(0, type, (int)n + 4), be32(buf + i + 8 + n));
        if (!memcmp(type, "IHDR", 4)) {
            CHECK_EQ(be32(type + 4), (uint32_t)c->w);
            CHECK_EQ(be32(type + 8), (uint32_t)h);
            depth = type[12];
            CHECK_EQ(type[13], 3);
        } else if (!memcmp(type, "IDAT", 4)) {
            memcpy(z + zn, type + 4, n);
            zn += (int)n;
        } else if (!memcmp(type, "tEXt", 4)) {
            text = n == 10 && !memcmp(type + 4, "Title\0Heat", 10);
        }
        chunks++;
        i += 12 + (int)n;
    }
    CHECK(chunks >= 4);
    CHECK_EQ(text, want_text);
    CHECK_EQ(depth, c->n <= 2 ? 1 : c->n <= 4 ? 2 : c->n <= 16 ? 4 : 8);
    CHECK_EQ(z[0], 0x78);
    CHECK_EQ((z[0] << 8 | z[1]) % 31, 0);
    mem_in_t in = {z + 2, zn - 6, 0};
    mem_out_t out = {raw, 0, (int)sizeof(raw)};
    memset(&inf, 0, sizeof(inf));
    inf.read = mem_read;
    inf.read_ctx = &in;
    inf.write = mem_write;
    inf.write_ctx = &out;
    CHECK_EQ(inflate_run(&inf), INFLATE_OK);
    int stride = (c->w * depth + 7) / 8;
    CHECK_EQ(out.n, h * (stride + 1));
    uint32_t a = 1, b = 0;
    for (int i = 0; i < out.n; i++) {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
    CHECK_EQ(be32(z + zn - 4), b << 16 | a);
    int bad = 0;
    for (int y = 0; y < h && out.n == h * (stride + 1); y++) {
        const uint8_t *r = raw + y * (stride + 1);
        bad += r[0] != 0;
        for (int x = 0; x < c->w; x++) {
            int bit = x * depth;
            int v = (r[1 + bit / 8] >> (8 - depth - bit % 8)) & ((1 << depth) - 1);
            bad += v != png_pixel(c, x, y);
        }
    }
    CHECK_EQ(bad, 0);
    printf("  %s: %d bytes for %d x %d, %d bits\n", path, len, c->w, h, depth);
    return len;
}

static void test_png(void)
{
    hal_fs_mkdir("/sd/PDA");
    uint8_t pal[256 * 3], row[400];
    for (int i = 0; i < 256; i++) {
        pal[3 * i] = pal[3 * i + 1] = pal[3 * i + 2] = (uint8_t)i;
    }
    const char *texts[] = {"Title", "Heat"};
    png_case_t c = {32, 256, 0};
    CHECK_EQ(png_write_indexed("/sd/PDA/small.png", c.w, 24, pal, 256, texts, 1, png_row, &c, row),
             0);
    check_png("/sd/PDA/small.png", &c, 24, true);
    c = (png_case_t){320, 256, 0}; /* more than 64 KB of rows */
    CHECK_EQ(png_write_indexed("/sd/PDA/big.png", c.w, 240, pal, 256, texts, 1, png_row, &c, row), 0);
    check_png("/sd/PDA/big.png", &c, 240, true);
    /* every depth, odd widths (a part byte at the end), runs and noise */
    static const int ns[] = {2, 3, 4, 8, 16, 17, 256};
    static const int ws[] = {1, 7, 13, 240, 333};
    int files = 0;
    for (int kind = 0; kind < 3; kind++) {
        for (unsigned i = 0; i < sizeof(ns) / sizeof(ns[0]); i++) {
            for (unsigned j = 0; j < sizeof(ws) / sizeof(ws[0]); j++) {
                c = (png_case_t){ws[j], ns[i], kind};
                CHECK_EQ(png_write_indexed("/sd/PDA/t.png", c.w, 41, pal, c.n, NULL, 0, png_row, &c,
                                           row),
                         0);
                check_png("/sd/PDA/t.png", &c, 41, false);
                files++;
            }
        }
    }
    /* a screen of 8 colours: small now (it was 96 KB) */
    c = (png_case_t){240, 8, 1};
    CHECK_EQ(png_write_indexed("/sd/PDA/screen.png", 240, 400, pal, 8, NULL, 0, png_row, &c, row), 0);
    CHECK(check_png("/sd/PDA/screen.png", &c, 400, false) < 8000);
    printf("  %d more pictures read back\n", files);
    CHECK(png_write_indexed("/sd/PDA/bad.png", 0, 10, pal, 256, NULL, 0, png_row, &c, row) < 0);
    CHECK(!fs_exists("/sd/PDA/bad.png"));
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    static const exp_module_t mod = {.vendor = EXP_VENDOR_PICO_PDA, .product = EXP_PRODUCT_THERMAL};
    part_module_in(&mod); /* the services talk to the module that is in */
    test_proto();
    test_session();
    test_png();
    TEST_MAIN_END();
}
