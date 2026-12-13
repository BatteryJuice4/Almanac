/*
 * touch_ft6x36.c — the touch screen: a FocalTech FT6206, FT6236, FT6336 or relative
 * (third_party/ft6x36-driver) on the shared I2C bus, as on many color TFT modules.
 * Implements hal_touch_*. Any chip.
 *
 * pins.h:
 *   I2C_ADDR_FT6X36   i2c     =0x38         fixed in the chip
 *   PIN_TOUCH_PENIRQ  wake                  INT, low while something touches
 *   PIN_TOUCH_RST     out?                  RST, low = reset
 *   TOUCH_SWAP_XY     value   =false        true if the picture is turned a quarter
 *   TOUCH_FLIP_X      value   =false        change it if left is right
 *   TOUCH_FLIP_Y      value   =false        change it if up is down
 *
 * The panel is capacitive: a finger or a stylus made for such screens, not a plastic one. The
 * chip gives pixels, so there is no calibration. Only the first finger is the pen; another
 * one counts once all have lifted.
 *
 * A task sleeps until INT falls, then reads every SAMPLE_MS until it rises again. While
 * nothing touches, the chip looks less often by itself; it is never off, so that a touch
 * can wake the device.
 *
 * UNTESTED ON HARDWARE.
 */
#include "drivers/drv.h"
#include "ft6x36.h"
#include "hal.h"
#include "os/evt.h"
#include "pins.h"
#include "port.h"

#define TAG "touch"

#define SAMPLE_MS   10  /* the chip has a new reading more than 60 times a second */
#define READY_MS    400 /* after power or a reset it may take this long to answer */
#define TOUCH_STACK 2048

static int bus_xfer(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx,
                    size_t nrx)
{
    (void)ctx;
    return port_i2c(addr, tx, ntx, rx, nrx);
}

static const ft6x36_bus_t s_bus = {NULL, bus_xfer};
static ft6x36_t s_dev = {.bus = &s_bus,
                         .addr = I2C_ADDR_FT6X36,
                         .swap_xy = TOUCH_SWAP_XY,
                         .flip_x = TOUCH_FLIP_X,
                         .flip_y = TOUCH_FLIP_Y};
static port_sem_t s_irq;

static void pen_irq(int pin)
{
    (void)pin;
    port_sem_give(s_irq);
}

static void wait_for_pen(void)
{
    port_sem_take(s_irq, 0); /* drop a stale give */
    port_pin_watch_on(PIN_TOUCH_PENIRQ, true);
    if (port_pin_get(PIN_TOUCH_PENIRQ)) {
        port_sem_take(s_irq, PORT_FOREVER);
    }
    port_pin_watch_on(PIN_TOUCH_PENIRQ, false);
}

static void touch_task(void *arg)
{
    (void)arg;
    bool down = false, over = false; /* over: the pen lifted, another finger is still there */
    int x = 0, y = 0, id = 0;
    for (;;) {
        if (!down && port_pin_get(PIN_TOUCH_PENIRQ)) {
            wait_for_pen(); /* all had lifted */
            over = false;
        }
        ft6x36_touch_t t[FT6X36_TOUCHES];
        int n = port_pin_get(PIN_TOUCH_PENIRQ) ? 0 : ft6x36_read(&s_dev, t), i = 0;
        while (down && i < n && t[i].id != id) {
            i++; /* another finger: not the pen */
        }
        over = over && n > 0;
        if (i < n && !over) {
            if (!down) {
                evt_post_pen(EVT_PEN_DOWN, t[i].x, t[i].y);
                down = true;
                id = t[i].id;
            } else if (t[i].x != x || t[i].y != y) {
                evt_post_pen(EVT_PEN_MOVE, t[i].x, t[i].y);
            }
            x = t[i].x;
            y = t[i].y;
        } else if (down) {
            evt_post_pen(EVT_PEN_UP, x, y);
            down = false;
            over = n > 0;
        }
        port_sleep_ms(SAMPLE_MS);
    }
}

static drv_state_t start(void);
const drv_t drv_touch_ft6x36 = {"touch (FT6x36)", start};

static drv_state_t start(void)
{
    drv_note(&drv_touch_ft6x36, "I2C 0x%02x, INT pin %d", I2C_ADDR_FT6X36, PIN_TOUCH_PENIRQ);
    uint64_t ready = READY_MS * 1000u;
#ifdef PIN_TOUCH_RST
    port_pin(PIN_TOUCH_RST, PORT_LOW);
    port_sleep_ms(5); /* 1 ms at least */
    port_pin(PIN_TOUCH_RST, PORT_HIGH);
    ready += port_time_us();
#endif
    bool there;
    while (!(there = drv_i2c_there(I2C_ADDR_FT6X36)) && port_time_us() < ready) {
        port_sleep_ms(20);
    }
    s_dev.w = hal_lcd_info()->width;
    s_dev.h = hal_lcd_info()->height;
    if (!there || ft6x36_init(&s_dev) != FT6X36_OK) {
        return DRV_MISSING;
    }
    s_irq = port_sem_new();
    port_pin(PIN_TOUCH_PENIRQ, PORT_PULLUP);
    if (!s_irq || !port_pin_watch(PIN_TOUCH_PENIRQ, PORT_FALLS | PORT_ONCE, pen_irq) ||
        !port_task("touch", touch_task, NULL, TOUCH_STACK, PORT_PRIO_HIGH)) {
        LOG_E(TAG, "no room for the touch task");
        return DRV_MISSING;
    }
    LOG_I(TAG, "chip 0x%02x, firmware 0x%02x", s_dev.chip, s_dev.firmware);
    drv_wake_line(PIN_TOUCH_PENIRQ, false, false, NULL);
    return DRV_PRESENT;
}

/* ---- HAL: nothing to calibrate ----------------------------------------------------------- */

bool hal_touch_needs_cal(void)
{
    return false;
}

void hal_touch_raw(bool on)
{
    (void)on;
}

bool hal_touch_set_cal(const int32_t raw[6], const int32_t px[6])
{
    (void)raw;
    (void)px;
    return false;
}
