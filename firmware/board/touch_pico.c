/*
 * touch_pico.c — the touch screen: TI TSC2007 (third_party/tsc2007-driver) on the main I2C
 * bus (board/i2c_pico.c), PENIRQ on PIN_TOUCH_PENIRQ. Implements hal_touch_*.
 *
 * A task sleeps on PENIRQ (low while the panel is pressed; the chip has its own pull-up).
 * While the pen is down it reads X, Y, Z1, Z2 every SAMPLE_MS, counts it a press when the
 * touch resistance is below R_PRESS_OHMS, and posts pen events mapped through the
 * calibration (os/touchcal.c hands it over at start-up), or raw while the Digitizer screen
 * asks for that. The first reading of each press is dropped: the panel is still settling
 * (datasheet SBAS405A, "Touch screen settling"). When PENIRQ is high again the task goes
 * back to sleep; nothing runs while the panel is not touched (§3 rules 1 and 6).
 *
 * Each reading waits 4 x 100 us for the conversions with a busy wait (shorter than a
 * FreeRTOS tick): about 4 % of a core while the pen is down, none otherwise.
 *
 * PROVISIONAL: R_PRESS_OHMS and X_PLATE_OHMS until the panel is chosen and tried.
 * UNTESTED ON HARDWARE.
 */
#include "FreeRTOS.h"
#include "board.h"
#include "hal.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "os/evt.h"
#include "pico/time.h"
#include "pins.h"
#include "semphr.h"
#include "task.h"
#include "tsc2007.h"

#define TAG "touch"

#define SAMPLE_MS     10   /* 100 readings a second while the pen is down */
#define R_PRESS_OHMS  3000 /* PROVISIONAL: below this a press, above it a brush or a lift */
#define X_PLATE_OHMS  400  /* PROVISIONAL: the panel's X-plate resistance (its datasheet) */
#define RAW_MOVE_MIN  4    /* raw mode: smaller changes are noise, not a move */
#define TOUCH_STACK   512  /* words */
#define TOUCH_PRIO    (tskIDLE_PRIORITY + 3) /* above the UI: pen samples are time-critical */

static int bus_xfer(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx,
                    size_t nrx)
{
    (void)ctx;
    return board_i2c_xfer(addr, tx, ntx, rx, nrx);
}

static void bus_delay_us(void *ctx, unsigned us)
{
    (void)ctx;
    busy_wait_us_32(us);
}

static const tsc2007_bus_t s_bus = {NULL, bus_xfer, bus_delay_us};
static tsc2007_t s_dev = {.bus = &s_bus, .addr = I2C_ADDR_TSC2007, .x_plate_ohms = X_PLATE_OHMS};
static bool s_present;
static volatile bool s_raw;
static tsc2007_cal_t s_cal;
static SemaphoreHandle_t s_irq;

static void irq_handler(void)
{
    if (gpio_get_irq_event_mask(PIN_TOUCH_PENIRQ) & GPIO_IRQ_EDGE_FALL) {
        gpio_acknowledge_irq(PIN_TOUCH_PENIRQ, GPIO_IRQ_EDGE_FALL);
        gpio_set_irq_enabled(PIN_TOUCH_PENIRQ, GPIO_IRQ_EDGE_FALL, false);
        BaseType_t woken = pdFALSE;
        xSemaphoreGiveFromISR(s_irq, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static bool pen_up_level(void)
{
    return gpio_get(PIN_TOUCH_PENIRQ); /* high: not touched */
}

/* Sleep until PENIRQ falls. The interrupt stays off while reading: talking to the chip
 * makes PENIRQ glitch (datasheet, "Touch Detect"). */
static void wait_for_pen(void)
{
    xSemaphoreTake(s_irq, 0); /* drop a stale give */
    gpio_acknowledge_irq(PIN_TOUCH_PENIRQ, GPIO_IRQ_EDGE_FALL);
    gpio_set_irq_enabled(PIN_TOUCH_PENIRQ, GPIO_IRQ_EDGE_FALL, true);
    if (pen_up_level()) {
        xSemaphoreTake(s_irq, portMAX_DELAY);
    }
    gpio_set_irq_enabled(PIN_TOUCH_PENIRQ, GPIO_IRQ_EDGE_FALL, false);
}

static void to_screen(const tsc2007_sample_t *s, int *x, int *y)
{
    if (s_raw) {
        *x = s->x;
        *y = s->y;
        return;
    }
    tsc2007_cal_t c;
    uint32_t st = hal_critical_enter();
    c = s_cal;
    hal_critical_exit(st);
    int32_t px, py;
    tsc2007_cal_apply(&c, s->x, s->y, &px, &py);
    const hal_lcd_info_t *p = hal_lcd_info();
    *x = px < 0 ? 0 : px >= p->width ? p->width - 1 : (int)px;
    *y = py < 0 ? 0 : py >= p->height ? p->height - 1 : (int)py;
}

static bool moved(int x0, int y0, int x1, int y1)
{
    int min = s_raw ? RAW_MOVE_MIN : 1;
    int dx = x1 - x0, dy = y1 - y0;
    return dx >= min || dx <= -min || dy >= min || dy <= -min;
}

static void touch_task(void *arg)
{
    (void)arg;
    bool down = false, settle = true;
    int x = 0, y = 0;
    for (;;) {
        if (pen_up_level()) {
            if (down) {
                evt_post_pen(EVT_PEN_UP, x, y);
                down = false;
            }
            wait_for_pen();
            settle = true;
        }
        tsc2007_sample_t s;
        bool pressed = tsc2007_read(&s_dev, &s) == TSC2007_OK && s.r_touch < R_PRESS_OHMS;
        if (pressed && settle) {
            settle = false; /* the first reading of a press is still settling */
        } else if (pressed) {
            int nx, ny;
            to_screen(&s, &nx, &ny);
            if (!down) {
                evt_post_pen(EVT_PEN_DOWN, nx, ny);
                down = true;
                x = nx;
                y = ny;
            } else if (moved(x, y, nx, ny)) {
                evt_post_pen(EVT_PEN_MOVE, nx, ny);
                x = nx;
                y = ny;
            }
        } else if (down) {
            evt_post_pen(EVT_PEN_UP, x, y); /* lifted, or now too light to count */
            down = false;
            settle = true;
        }
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS)); /* PENIRQ is valid again by then (~100 us) */
    }
}

bool touch_pico_init(void)
{
    if (tsc2007_init(&s_dev, 0) != TSC2007_OK) {
        LOG_W(TAG, "TSC2007 did not answer; no touch");
        return false;
    }
    tsc2007_cal_default(&s_cal, hal_lcd_info()->width, hal_lcd_info()->height);
    s_irq = xSemaphoreCreateBinary();
    gpio_init(PIN_TOUCH_PENIRQ);
    gpio_set_dir(PIN_TOUCH_PENIRQ, GPIO_IN);
    gpio_disable_pulls(PIN_TOUCH_PENIRQ); /* the TSC2007 pulls it up (50 kΩ) */
    gpio_add_raw_irq_handler_with_order_priority_masked64(
        1ull << PIN_TOUCH_PENIRQ, irq_handler, GPIO_RAW_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);
    irq_set_enabled(IO_IRQ_BANK0, true);
    if (!s_irq || xTaskCreate(touch_task, "touch", TOUCH_STACK, NULL, TOUCH_PRIO, NULL) != pdPASS) {
        LOG_E(TAG, "no memory for the touch task");
        return false;
    }
    s_present = true;
    LOG_I(TAG, "TSC2007 ready");
    return true;
}

/* ---- HAL ------------------------------------------------------------------------------- */

bool hal_touch_needs_cal(void)
{
    return s_present;
}

void hal_touch_raw(bool on)
{
    s_raw = on;
}

bool hal_touch_set_cal(const int32_t raw[6], const int32_t px[6])
{
    int32_t rx[3] = {raw[0], raw[2], raw[4]}, ry[3] = {raw[1], raw[3], raw[5]};
    int32_t sx[3] = {px[0], px[2], px[4]}, sy[3] = {px[1], px[3], px[5]};
    tsc2007_cal_t c;
    if (tsc2007_cal_compute(rx, ry, sx, sy, &c) != TSC2007_OK) {
        return false;
    }
    uint32_t st = hal_critical_enter();
    s_cal = c;
    hal_critical_exit(st);
    return true;
}
