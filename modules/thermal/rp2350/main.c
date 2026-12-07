/*
 * main.c — the thermal camera module (docs/thermal.md): the MLX90640's calibration is read
 * once at power-on, then the link's logic (thermod.c) runs, and frames are put together
 * from the sensor's two subpages (chess pattern) and calculated with Melexis's library.
 * The PDA powers the module only while its Thermal app runs (ID flag bit 4), so there is
 * no sleep here. Untested on hardware.
 */
#include <stdint.h> /* before Melexis's header, which needs it */
#include <stdio.h>
#include <string.h>

#include "MLX90640_API.h"
#include "MLX90640_I2C_Driver.h"
#include "board.h"
#include "hardware/irq.h"
#include "hardware/uart.h"
#include "pico/stdlib.h"
#include "thermod.h"

#define FW_VERSION "rp2350 1.0"
#define TA_SHIFT                                                                                   \
    8.0f /* reflected temperature = the sensor's own less 8 °C (open air;                          \
            Melexis's application note) */

static thermod_t s_mod;
static paramsMLX90640 s_params;
static uint16_t s_ee[832], s_frame[834];
static float s_to[THERM_PIXELS];
static bool s_calibrated, s_on;
static uint8_t s_got; /* subpages of the frame in progress (bit 0, bit 1) */

/* ---- The link's UART: bytes from the PDA into a ring, by interrupt ---- */
static volatile uint8_t s_ring[512];
static volatile uint16_t s_head, s_tail;

static void uart_irq(void)
{
    while (uart_is_readable(LINK_UART)) {
        uint8_t b = (uint8_t)uart_getc(LINK_UART);
        uint16_t next = (uint16_t)((s_head + 1) % sizeof(s_ring));
        if (next != s_tail) { /* full: the byte is lost and the frame's CRC will say so */
            s_ring[s_head] = b;
            s_head = next;
        }
    }
}

static void hw_send(void *ctx, const uint8_t *f, int len)
{
    (void)ctx;
    uart_write_blocking(LINK_UART, f, (size_t)len);
}

/* ---- The sensor ---- */

static bool hw_sensor(void *ctx, int rate)
{
    (void)ctx;
    if (rate < 0) {
        s_on = false;
        return true;
    }
    if (!s_calibrated) {
        return false;
    }
    /* Each subpage at twice the frame rate: refresh codes 1 (1 Hz) .. 5 (16 Hz) */
    if (MLX90640_SetRefreshRate(MLX_ADDR, (uint8_t)(rate + 1)) != 0 ||
        MLX90640_SetChessMode(MLX_ADDR) != 0) {
        return false;
    }
    /* Faster subpages need a faster bus to be read in time */
    MLX90640_I2CFreqSet(rate >= THERM_RATE_4 ? 1000 : 400);
    s_on = true;
    s_got = 0;
    return true;
}

/* Status register 0x8000 bit 3: a new subpage is in RAM (datasheet §11.2.2). */
static bool data_ready(void)
{
    uint16_t status;
    return MLX90640_I2CRead(MLX_ADDR, 0x8000, 1, &status) == 0 && (status & 0x0008);
}

static bool hw_frame(void *ctx, float emissivity, float *to, float *ambient)
{
    (void)ctx;
    if (!s_on || !data_ready()) {
        return false;
    }
    if (MLX90640_GetFrameData(MLX_ADDR, s_frame) < 0) {
        return false;
    }
    float ta = MLX90640_GetTa(s_frame, &s_params);
    MLX90640_CalculateTo(s_frame, &s_params, emissivity, ta - TA_SHIFT, s_to);
    s_got |= (uint8_t)(1u << MLX90640_GetSubPageNumber(s_frame));
    if (s_got != 3) {
        return false; /* half the pixels so far */
    }
    s_got = 0;
    MLX90640_BadPixelsCorrection(s_params.brokenPixels, s_to, 1, &s_params);
    MLX90640_BadPixelsCorrection(s_params.outlierPixels, s_to, 1, &s_params);
    memcpy(to, s_to, sizeof(s_to));
    *ambient = ta;
    return true;
}

static const thermod_hw_t HW = {hw_send, hw_sensor, hw_frame, NULL};

int main(void)
{
    stdio_init_all();
    uart_init(LINK_UART, LINK_BAUD);
    gpio_set_function(LINK_TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(LINK_RX_PIN, GPIO_FUNC_UART);
    uart_set_fifo_enabled(LINK_UART, true);
    int irq = LINK_UART == uart0 ? UART0_IRQ : UART1_IRQ;
    irq_set_exclusive_handler(irq, uart_irq);
    irq_set_enabled(irq, true);
    uart_set_irq_enables(LINK_UART, true, false);

    MLX90640_I2CInit();
    sleep_ms(80); /* the sensor's start-up time (datasheet §10.1: 80 ms + 2 subpages) */
    s_calibrated =
        MLX90640_DumpEE(MLX_ADDR, s_ee) == 0 && MLX90640_ExtractParameters(s_ee, &s_params) == 0;
    printf("thermal: sensor %s\n", s_calibrated ? "ready" : "not found or not calibrated");
    thermod_init(&s_mod, &HW, "MLX90640BAA", 55, FW_VERSION);

    for (;;) {
        uint32_t now = to_ms_since_boot(get_absolute_time());
        while (s_tail != s_head) {
            uint8_t b = s_ring[s_tail];
            s_tail = (uint16_t)((s_tail + 1) % sizeof(s_ring));
            thermod_rx(&s_mod, &b, 1, now);
        }
        thermod_poll(&s_mod, now);
        /* Until a byte arrives (its interrupt is an event) or 1 ms passes */
        best_effort_wfe_or_timeout(make_timeout_time_ms(1));
    }
}
