/*
 * lcd_pico.c — the display HAL (hal.h) on the board: the Sharp LS044Q7DH01 through
 * the Sharp memory LCD driver (third_party/sharp-memory-lcd-driver, our own MIT repo),
 * on its own PIO-driven serial bus (pins.h: PIN_LCD_*).
 *
 * UNTESTED ON HARDWARE. The panel is write-only, so it cannot be probed: the build says
 * whether it is fitted (CMake option PDA_LCD_FITTED, off by default). Without it the HAL
 * reports no display, touches no pins, and the firmware runs in serial-only test mode.
 *
 * Bus: the PIO program in lcd.pio clocks bytes out LSB first at LCD_SCLK_HZ; DMA feeds it
 * one line packet at a time (the driver alternates two buffers), and its completion
 * interrupt gives a semaphore, so the UI task sleeps while a frame goes out. SCS is a
 * GPIO with the spec's setup (3 us) and hold (1 us) times.
 *
 * Power (LCP2111038A §6-2), with the 5 V boost on PIN_LCD_BOOST_EN:
 *   on:  boost on, wait for 5 V; All Clear (T2); DISP high; >= 100 us (T3); EXTCOMIN on;
 *        >= 100 us (T4).
 *   off: All Clear (T5); DISP low; EXTCOMIN off; >= 100 us (T6); boost off; pins low.
 * EXTCOMIN is the RTC's 1 Hz CLKOUT (EXTMODE strapped high), switched by
 * rtc_pico_extcomin() (board/rtc_pico.c): off whenever the panel is unpowered, or the
 * CLKOUT would feed it (CLAUDE.md §3 rule 5). Without the RTC chip the panel gets no COM
 * inversion: fine for a bench test of a few minutes, not for use.
 *
 * Mounting: LCD_ROT says how the panel sits; flip it to MIP_ROT_270 if the picture comes
 * out upside down. LCD_WHITE_ONE: Sharp's sheet does not state the pixel polarity.
 */
#include <string.h>

#include "FreeRTOS.h"
#include "board.h"
#include "hal.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "lcd.pio.h"
#include "mip_lcd.h"
#include "pico/time.h"
#include "pins.h"
#include "semphr.h"
#include "task.h"

#define TAG             "lcd"
#define LCD_SCLK_HZ     2000000 /* the most LCP2111038A Table 6-3-1 allows (1 MHz typical) */
#define LCD_POWER_UP_MS 5       /* boost output rise; set from the chosen boost's datasheet */
#define LCD_REFRESH_MS  60000   /* rewrite every line this often (static, LCP2111038A p.4) */
#define LCD_ROT         MIP_ROT_90
#define LCD_WHITE_ONE   true
#ifdef PDA_LCD_FITTED
#define LCD_FITTED 1
#else
#define LCD_FITTED 0
#endif

static const hal_lcd_info_t s_info = {"ls044", 240, 320, 284, false};

static bool s_present, s_powered, s_bus_ready, s_in_flight;
static PIO s_pio;
static uint s_sm, s_offset;
static uint s_dma; /* valid once s_bus_ready */
static SemaphoreHandle_t s_done;
static uint64_t s_last_full_ms;
static uint8_t s_shadow[240 * 320 / 8]; /* what the panel shows; read on every flush */

const hal_lcd_info_t *hal_lcd_info(void)
{
    return &s_info;
}

/* ---- Bus ------------------------------------------------------------------------------- */

static void dma_irq(void)
{
    if (s_bus_ready && dma_channel_get_irq1_status(s_dma)) {
        dma_channel_acknowledge_irq1(s_dma);
        BaseType_t woken = pdFALSE;
        xSemaphoreGiveFromISR(s_done, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static bool bus_setup(void)
{
    if (s_bus_ready) {
        return true;
    }
    s_done = xSemaphoreCreateBinary();
    if (!s_done ||
        !pio_claim_free_sm_and_add_program_for_gpio_range(&mip_lcd_program, &s_pio, &s_sm,
                                                          &s_offset, PIN_LCD_SCLK, 2, true)) {
        LOG_E(TAG, "no free PIO state machine for the display");
        return false;
    }
    int ch = dma_claim_unused_channel(false);
    if (ch < 0) {
        LOG_E(TAG, "no free DMA channel for the display");
        return false;
    }
    s_dma = (uint)ch;

    /* SI = out pin, SCLK = side-set pin; both start low. */
    pio_sm_config c = mip_lcd_program_get_default_config(s_offset);
    sm_config_set_out_pins(&c, PIN_LCD_SI, 1);
    sm_config_set_sideset_pins(&c, PIN_LCD_SCLK);
    sm_config_set_out_shift(&c, true, true, 8); /* right shift = LSB first, autopull 8 */
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (4.0f * LCD_SCLK_HZ));
    pio_gpio_init(s_pio, PIN_LCD_SI);
    pio_gpio_init(s_pio, PIN_LCD_SCLK);
    pio_sm_set_pins_with_mask(s_pio, s_sm, 0, (1u << PIN_LCD_SI) | (1u << PIN_LCD_SCLK));
    pio_sm_set_consecutive_pindirs(s_pio, s_sm, PIN_LCD_SI, 1, true);
    pio_sm_set_consecutive_pindirs(s_pio, s_sm, PIN_LCD_SCLK, 1, true);
    pio_sm_init(s_pio, s_sm, s_offset, &c);
    pio_sm_set_enabled(s_pio, s_sm, true);

    dma_channel_config d = dma_channel_get_default_config(s_dma);
    channel_config_set_transfer_data_size(&d, DMA_SIZE_8); /* a byte lands in bits 0-7 */
    channel_config_set_read_increment(&d, true);
    channel_config_set_write_increment(&d, false);
    channel_config_set_dreq(&d, pio_get_dreq(s_pio, s_sm, true));
    dma_channel_configure(s_dma, &d, &s_pio->txf[s_sm], NULL, 0, false);
    irq_add_shared_handler(DMA_IRQ_1, dma_irq, PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);
    dma_channel_set_irq1_enabled(s_dma, true);
    irq_set_enabled(DMA_IRQ_1, true);
    s_bus_ready = true;
    return true;
}

/* Wait for the DMA transfer in flight, if any. */
static void dma_wait(void)
{
    if (s_in_flight) {
        if (xSemaphoreTake(s_done, pdMS_TO_TICKS(100)) != pdTRUE) {
            LOG_E(TAG, "display transfer timed out");
            dma_channel_abort(s_dma);
        }
        s_in_flight = false;
    }
}

/* Wait until the PIO has clocked out its last bit: at most 8 FIFO bytes plus the OSR,
 * about 35 us at 2 MHz, so this short spin is the end of a frame, not a poll loop. */
static void pio_drain(void)
{
    uint32_t stall = 1u << (PIO_FDEBUG_TXSTALL_LSB + s_sm);
    s_pio->fdebug = stall; /* clear, then wait for the SM to stall on an empty FIFO */
    while (!pio_sm_is_tx_fifo_empty(s_pio, s_sm) || !(s_pio->fdebug & stall)) {
        tight_loop_contents();
    }
}

static void bus_select(void *ctx, bool on)
{
    (void)ctx;
    if (on) {
        gpio_put(PIN_LCD_SCS, 1);
        busy_wait_us_32(3); /* tsSCS */
    } else {
        busy_wait_us_32(1); /* thSCS, after the last bit (bus_wait came first) */
        gpio_put(PIN_LCD_SCS, 0);
        busy_wait_us_32(1); /* SCS low width before the next frame */
    }
}

static void bus_send(void *ctx, const uint8_t *data, size_t n)
{
    (void)ctx;
    dma_wait();
    xSemaphoreTake(s_done, 0); /* drop a stale give */
    s_in_flight = true;
    dma_channel_transfer_from_buffer_now(s_dma, data, (uint32_t)n);
}

static void bus_wait(void *ctx)
{
    (void)ctx;
    dma_wait();
    pio_drain();
}

static const mip_bus_t s_bus = {NULL, bus_select, bus_send, bus_wait};
static mip_lcd_t s_lcd = {.bus = &s_bus,
                          .panel_w = 320,
                          .panel_h = 240,
                          .rot = LCD_ROT,
                          .white_one = LCD_WHITE_ONE,
                          .shadow = s_shadow};

/* ---- Power ----------------------------------------------------------------------------- */

static void out_low(uint pin)
{
    gpio_init(pin);
    gpio_put(pin, 0);
    gpio_set_dir(pin, GPIO_OUT);
}

bool lcd_pico_power(bool on)
{
    if (!s_present || on == s_powered) {
        return s_powered == on;
    }
    if (on) {
        gpio_put(PIN_LCD_BOOST_EN, 1);
        vTaskDelay(pdMS_TO_TICKS(LCD_POWER_UP_MS));
        mip_lcd_clear(&s_lcd); /* T2: pixel memory initialised to white */
        gpio_put(PIN_LCD_DISP, 1);
        busy_wait_us_32(100); /* T3 */
        if (!rtc_pico_extcomin(true)) {
            LOG_W(TAG, "no RTC for EXTCOMIN: COM inversion is off (bench test only)");
        }
        busy_wait_us_32(100); /* T4 */
        s_last_full_ms = hal_time_ms();
        s_powered = true;
    } else {
        mip_lcd_clear(&s_lcd); /* T5 */
        gpio_put(PIN_LCD_DISP, 0);
        rtc_pico_extcomin(false);
        busy_wait_us_32(100); /* T6 */
        gpio_put(PIN_LCD_SCS, 0);
        gpio_put(PIN_LCD_BOOST_EN, 0); /* SI and SCLK idle low already */
        s_powered = false;
    }
    return true;
}

bool hal_lcd_init(void)
{
    if (!LCD_FITTED) {
        LOG_W(TAG, "no display in this build (PDA_LCD_FITTED off)");
        return false;
    }
    out_low(PIN_LCD_BOOST_EN);
    out_low(PIN_LCD_DISP);
    out_low(PIN_LCD_SCS);
    if (!mip_lcd_init(&s_lcd) || !bus_setup()) {
        return false;
    }
    s_present = true;
    lcd_pico_power(true);
    LOG_I(TAG, "Sharp LS044Q7DH01, %d x %d, SCLK %u kHz", s_info.width, s_info.height,
          (unsigned)(LCD_SCLK_HZ / 1000));
    return true;
}

bool hal_lcd_present(void)
{
    return s_present;
}

void hal_lcd_set_mode(hal_lcd_mode_t mode)
{
    (void)mode; /* black and white panel: the mono mapping always applies */
}

/* hal.h's framebuffer: 4 bits per pixel, even x in the low nibble; white is color 7 and
 * every other color is black, as in mono mode (ui/color.h). */
static bool fb_white(void *ctx, int x, int y)
{
    const uint8_t *fb = ctx;
    uint32_t i = (uint32_t)y * (uint32_t)s_info.width + (uint32_t)x;
    uint8_t b = fb[i / 2];
    return (((i & 1) ? (b >> 4) : b) & 7u) == 7u;
}

void hal_lcd_flush(const uint8_t *fb, int y0, int y1)
{
    if (!s_present || !s_powered) {
        return;
    }
    uint64_t now = hal_time_ms();
    bool all = now - s_last_full_ms >= LCD_REFRESH_MS;
    if (all) {
        s_last_full_ms = now;
    }
    mip_lcd_update(&s_lcd, fb_white, (void *)fb, y0, y1, all);
}
