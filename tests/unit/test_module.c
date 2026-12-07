/*
 * test_module.c — the module API for apps (pda.h revision 7, os/pda_api.c): what a module
 * reports, its ID data, I2C refusing the device's own addresses, the UART refused for
 * modules the system drives, a module powered only while its app runs being powered for
 * the app that talks to it, the events, and the Lua calls.
 */
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "lua/lua_rt.h"
#include "os/evt.h"
#include "os/exp.h"
#include "os/fs.h"
#include "os/pda_rt.h"
#include "pda.h"
#include "test.h"
#include "test_data.h"

void fake_exp_insert(const uint8_t *id, int (*i2c)(uint8_t, const uint8_t *, int, uint8_t *, int));
bool fake_exp_powered(void);
uint32_t fake_exp_baud(void);
int fake_exp_uart_feed(const uint8_t *data, int len);
int fake_exp_uart_sent(uint8_t *buf, int cap);

/* A chip at 0x49 that answers with its register pointer + 1, twice. */
static int g_i2c_calls;
static int chip(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    g_i2c_calls++;
    if (addr != 0x49) {
        return -1;
    }
    for (int i = 0; i < nrx; i++) {
        rx[i] = (uint8_t)((ntx ? tx[0] : 0) + 1);
    }
    return 0;
}

/* Drains the queue into exp_handle(); returns the last id it left for the app (0: none). */
static int pump(void)
{
    evt_t e;
    int app = 0;
    while (evt_poll(&e)) {
        if (e.type == EVT_EXP && !exp_handle(&e)) {
            app = e.ctl.id;
        }
    }
    return app;
}

static void plug(const exp_module_t *m, const uint8_t *data, int n)
{
    uint8_t img[256];
    exp_build_id(m, img);
    exp_id_set_data(img, data, n);
    fake_exp_insert(img, chip);
    evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, 1);
    pump();
}

static void unplug(void)
{
    fake_exp_insert(NULL, NULL);
    evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, 0);
    pump();
}

static const exp_module_t MAKER = {.flags = EXP_FLAG_UART | EXP_FLAG_INT,
                                   .vendor = EXP_VENDOR_PICO_PDA,
                                   .product = EXP_PRODUCT_MAKER,
                                   .revision = 2,
                                   .max_ma = 50,
                                   .baud = 115200,
                                   .app = "terminal",
                                   .name = "Maker Module"};

static void test_none(void)
{
    pda_module_t m;
    memset(&m, 0x55, sizeof(m));
    CHECK_EQ(pda_module_info(&m), 0);
    CHECK_EQ(m.vendor, 0); /* zeroed */
    uint8_t b[4];
    CHECK_EQ(pda_module_data(b, sizeof(b)), PDA_E_NOENT);
    CHECK_EQ(pda_module_i2c(0x49, "\0", 1, b, 2), PDA_E_NOENT);
    CHECK_EQ(pda_module_uart_open(0), PDA_E_NOENT);
    CHECK_EQ(pda_module_uart_write("x", 1), PDA_E_NOENT);
    CHECK_EQ(pda_module_uart_read(b, sizeof(b)), PDA_E_NOENT);
}

static void test_maker(void)
{
    uint8_t data[52] = {1, 0x49, 0x20, 0, 0xE8, 0x03};
    memcpy(data + 20, "A0", 2);
    plug(&MAKER, data, sizeof(data));
    CHECK(fake_exp_powered());
    CHECK(fake_exp_baud() == 115200u);

    pda_module_t m;
    CHECK_EQ(pda_module_info(&m), 1);
    CHECK_EQ(m.vendor, 1);
    CHECK_EQ(m.product, 9);
    CHECK_EQ(m.revision, 2);
    CHECK_EQ(m.flags, PDA_MODULE_F_UART | PDA_MODULE_F_INT);
    CHECK_EQ(m.max_ma, 50);
    CHECK(m.baud == 115200u);
    CHECK(!strcmp(m.app, "terminal"));
    CHECK(!strcmp(m.name, "Maker Module"));
    CHECK_EQ(m.powered, 1);

    uint8_t d[PDA_MODULE_DATA_SIZE + 10];
    CHECK_EQ(pda_module_data(d, sizeof(d)), PDA_MODULE_DATA_SIZE);
    CHECK(!memcmp(d, data, sizeof(data)));
    CHECK_EQ(d[60], 0); /* the rest is zero */
    CHECK_EQ(pda_module_data(d, 3), 3);

    /* I2C: the module's chip; nobody at 0x22; the device's own addresses refused before
     * the bus is touched */
    uint8_t rx[2] = {0};
    CHECK_EQ(pda_module_i2c(0x49, "\x05", 1, rx, 2), PDA_OK);
    CHECK_EQ(rx[0], 6);
    CHECK_EQ(rx[1], 6);
    CHECK_EQ(pda_module_i2c(0x22, "\x05", 1, NULL, 0), PDA_E_IO);
    int calls = g_i2c_calls;
    static const uint8_t own[] = {0x34, 0x48, 0x50, 0x51, 0x80, 0xFF};
    for (unsigned i = 0; i < sizeof(own); i++) {
        CHECK_EQ(pda_module_i2c(own[i], "\0", 1, rx, 1), PDA_E_INVAL);
    }
    CHECK_EQ(pda_module_i2c(0x49, NULL, 0, NULL, 0), PDA_E_INVAL); /* nothing to do */
    CHECK_EQ(pda_module_i2c(0x49, NULL, 1, rx, 1), PDA_E_INVAL);
    CHECK_EQ(g_i2c_calls, calls);

    /* UART: its own speed, another one, back to its own when the app stops */
    CHECK_EQ(pda_module_uart_open(0), PDA_OK);
    CHECK(fake_exp_baud() == 115200u);
    CHECK_EQ(pda_module_uart_open(9600), PDA_OK);
    CHECK(fake_exp_baud() == 9600u);
    CHECK_EQ(pda_module_uart_open(100), PDA_E_INVAL);
    CHECK_EQ(pda_module_uart_write("hello", 5), 5);
    uint8_t got[16];
    CHECK_EQ(fake_exp_uart_sent(got, sizeof(got)), 5);
    CHECK(!memcmp(got, "hello", 5));
    fake_exp_uart_feed((const uint8_t *)"ok\r\n", 4);
    char in[16];
    CHECK_EQ(pda_module_uart_read(in, sizeof(in)), 4);
    CHECK(!memcmp(in, "ok\r\n", 4));
    CHECK_EQ(pda_module_uart_read(in, sizeof(in)), 0);
    CHECK_EQ(pda_module_uart_write(NULL, 3), PDA_E_INVAL);
    pda_rt_end();
    CHECK(fake_exp_baud() == 115200u);
    CHECK(fake_exp_powered()); /* the Maker module stays on */

    /* The events an app sees */
    pda_rt_begin("t", false);
    static const struct {
        int id, want;
    } evs[] = {{EXP_EV_READY, PDA_MODULE_READY},
               {EXP_EV_REMOVED, PDA_MODULE_REMOVED},
               {HAL_EXP_EV_INT, PDA_MODULE_INT},
               {HAL_EXP_EV_UART, PDA_MODULE_DATA}};
    for (unsigned i = 0; i < sizeof(evs) / sizeof(evs[0]); i++) {
        evt_t e = {.type = EVT_EXP};
        e.ctl.id = (uint16_t)evs[i].id;
        pda_event_t pe;
        CHECK(pda_rt_translate(&e, &pe));
        CHECK_EQ(pe.type, PDA_EVT_MODULE);
        CHECK_EQ(pe.id, evs[i].want);
    }
    evt_t det = {.type = EVT_EXP};
    det.ctl.id = HAL_EXP_EV_DETECT;
    pda_event_t pe;
    CHECK(!pda_rt_translate(&det, &pe)); /* the OS's own */
    unplug();
    CHECK_EQ(pda_module_info(&m), 0);
}

/* Modules the system drives: their UART is not the app's; I2C still is. */
static void test_busy(void)
{
    exp_module_t gps = MAKER;
    gps.product = EXP_PRODUCT_GPS;
    gps.flags = EXP_FLAG_UART;
    gps.baud = 9600;
    snprintf(gps.app, sizeof(gps.app), "gps");
    plug(&gps, NULL, 0);
    CHECK_EQ(pda_module_uart_open(0), PDA_E_BUSY);
    CHECK_EQ(pda_module_uart_write("x", 1), PDA_E_BUSY);
    char b[4];
    CHECK_EQ(pda_module_uart_read(b, sizeof(b)), PDA_E_BUSY);
    CHECK_EQ(pda_module_i2c(0x49, "\0", 1, b, 1), PDA_OK);
    pda_rt_end();
    unplug();
    pda_rt_begin("t", false);
}

/* A module powered only while its own app runs: off for this app until it talks to it,
 * then on until the app stops. */
static void test_app_power(void)
{
    exp_module_t m = MAKER;
    m.vendor = EXP_VENDOR_TEST;
    m.product = 0x0042;
    m.flags = EXP_FLAG_UART | EXP_FLAG_APP_POWER;
    snprintf(m.app, sizeof(m.app), "someapp");
    plug(&m, NULL, 0);
    CHECK(!fake_exp_powered());
    pda_module_t info;
    CHECK_EQ(pda_module_info(&info), 1);
    CHECK_EQ(info.powered, 0);
    uint8_t rx[1];
    CHECK_EQ(pda_module_i2c(0x49, "\0", 1, rx, 1), PDA_OK); /* powers it */
    CHECK(fake_exp_powered());
    CHECK(fake_exp_baud() == 115200u);
    CHECK_EQ(pump(), EXP_EV_READY);
    CHECK_EQ(pda_module_info(&info), 1);
    CHECK_EQ(info.powered, 1);
    pda_rt_end();
    CHECK(!fake_exp_powered());
    pda_rt_begin("t", false);
    CHECK_EQ(pda_module_uart_write("x", 1), 1); /* again for the next app */
    CHECK(fake_exp_powered());
    CHECK_EQ(fake_exp_uart_sent(rx, sizeof(rx)), 1);
    pump();
    unplug();
    pda_rt_end();
    pda_rt_begin("t", false);
}

/* The Lua calls (lua/lua_pda.c) */
static void test_lua(void)
{
    plug(&MAKER, (const uint8_t *)"\x01\x49\x20", 3);
    fs_mkdirs("/sd/PDA/dev/m.pda");
    static const char *src = "local app = {}\n"
                             "function app.start()\n"
                             "  local m = pda.module()\n"
                             "  assert(m.name == 'Maker Module' and m.product == 9 and m.powered)\n"
                             "  local d = pda.module_data()\n"
                             "  assert(#d == 186 and d:byte(2) == 0x49)\n"
                             "  assert(pda.i2c(0x49, '\\5', 2) == '\\6\\6')\n"
                             "  assert(pda.i2c(0x49, 'ab') == '')\n"
                             "  local v, why = pda.i2c(0x50, '', 1)\n"
                             "  assert(v == nil and why == 'invalid')\n"
                             "  v, why = pda.i2c(0x22, 'x')\n"
                             "  assert(v == nil and why == 'no answer')\n"
                             "  assert(pda.uart_open(19200))\n"
                             "  assert(pda.uart_write('hi') == 2)\n"
                             "  assert(pda.uart_read() == 'yo')\n"
                             "  assert(pda.uart_read(8) == '')\n"
                             "  pda.write('ok.txt', 'ok')\n"
                             "end\n"
                             "return app\n";
    fs_write_file("/sd/PDA/dev/m.pda/main.lua", src, (int)strlen(src));
    fake_exp_uart_feed((const uint8_t *)"yo", 2);
    CHECK(lua_rt_start_dir("m", "M", "/sd/PDA/dev/m.pda"));
    CHECK(fake_exp_baud() == 19200u);
    uint8_t got[8];
    CHECK_EQ(fake_exp_uart_sent(got, sizeof(got)), 2);
    char ok[4] = {0};
    CHECK_EQ(fs_read_file("/sd/PDA/appdata/m/ok.txt", ok, 3), 2);
    lua_rt_stop();
    CHECK(fake_exp_baud() == 115200u); /* its own speed again */
    unplug();

    /* Without a module */
    static const char *none = "local app = {}\n"
                              "function app.start()\n"
                              "  assert(pda.module() == nil and pda.module_data() == nil)\n"
                              "  local v, why = pda.uart_write('x')\n"
                              "  assert(v == nil and why == 'no module')\n"
                              "  pda.write('none.txt', 'ok')\n"
                              "end\n"
                              "return app\n";
    fs_write_file("/sd/PDA/dev/m.pda/main.lua", none, (int)strlen(none));
    CHECK(lua_rt_start_dir("m", "M", "/sd/PDA/dev/m.pda"));
    CHECK(fs_read_file("/sd/PDA/appdata/m/none.txt", ok, 3) == 2);
    lua_rt_stop();
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    evt_init();
    exp_init();
    pda_rt_begin("t", false);
    test_none();
    test_maker();
    test_busy();
    test_app_power();
    pda_rt_end();
    test_lua();
    TEST_MAIN_END();
}
