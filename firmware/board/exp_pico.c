/*
 * exp_pico.c — the expansion connector (hal.h, docs/expansion.md) on Rev 0.
 *
 * UNTESTED ON HARDWARE (no module or carrier board yet).
 *
 * EXP_DET (GP3) and EXP_INT (GP2) are inputs with pull-ups; their edges post EVT_EXP from
 * a raw GPIO interrupt handler (shared with other drivers' pins). The ID EEPROM is read
 * on the main I2C bus. The UART (uart0, GP0/GP1) uses interrupt-driven ring buffers in
 * both directions, so writes never wait for the wire. EXP_3V3's load-switch enable is a
 * TCA8418 GPIO; that driver arrives in Phase 1, so until then tca8418_gpio_write() below
 * is a stand-in that reports failure (and the module stays unpowered on real hardware).
 *
 * Power (CLAUDE.md §3): with EXP_3V3 off the UART and CS pins are high-impedance inputs
 * with no pulls, so nothing feeds a module through them. Phase 2 adds EXP_DET and EXP_INT
 * as Pstate wake pins.
 */
#include <string.h>

#include "FreeRTOS.h"
#include "board.h"
#include "hal.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "hardware/irq.h"
#include "hardware/uart.h"
#include "os/evt.h"
#include "pins.h"
#include "task.h"

#define TAG          "exp"
#define I2C_INST     (PIN_I2C_INST ? i2c1 : i2c0)
#define UART_INST    (PIN_EXP_UART_INST ? uart1 : uart0)
#define UART_IRQ     (PIN_EXP_UART_INST ? UART1_IRQ : UART0_IRQ)
#define I2C_HZ       100000
#define SETTLE_MS    10 /* EXP_3V3 rise and the EEPROM's power-up */
#define TX_SIZE      1024
#define I2C_TIMEOUT  20000 /* us per transfer */

/* Phase 1's TCA8418 driver replaces this (a strong definition wins). */
__attribute__((weak)) bool tca8418_gpio_write(int pin, bool high)
{
    (void)pin;
    (void)high;
    return false;
}

static bool s_powered, s_uart_on, s_i2c_ready, s_irq_hooked;
static volatile bool s_rx_posted;
static uint8_t s_rx[HAL_EXP_UART_RX], s_tx[TX_SIZE];
static volatile unsigned s_rx_head, s_rx_tail, s_tx_head, s_tx_tail; /* free-running */

/* ---- Pins and interrupts --------------------------------------------------------------- */

static void pin_float(uint pin)
{
    gpio_init(pin); /* input */
    gpio_disable_pulls(pin);
}

static void gpio_irq(void)
{
    uint32_t det = gpio_get_irq_event_mask(PIN_EXP_DET);
    if (det) {
        gpio_acknowledge_irq(PIN_EXP_DET, det);
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, !gpio_get(PIN_EXP_DET));
    }
    uint32_t in = gpio_get_irq_event_mask(PIN_EXP_INT);
    if (in) {
        gpio_acknowledge_irq(PIN_EXP_INT, in);
        if (s_powered) {
            evt_post_ctl(EVT_EXP, HAL_EXP_EV_INT, 0);
        }
    }
}

static void hook_pins(void)
{
    if (s_irq_hooked) {
        return;
    }
    s_irq_hooked = true;
    gpio_init(PIN_EXP_DET);
    gpio_pull_up(PIN_EXP_DET);
    gpio_init(PIN_EXP_INT);
    gpio_pull_up(PIN_EXP_INT);
    pin_float(PIN_EXP_UART_TX);
    pin_float(PIN_EXP_UART_RX);
    pin_float(PIN_EXP_CS);
    gpio_add_raw_irq_handler_masked((1u << PIN_EXP_DET) | (1u << PIN_EXP_INT), gpio_irq);
    gpio_set_irq_enabled(PIN_EXP_DET, GPIO_IRQ_EDGE_FALL | GPIO_IRQ_EDGE_RISE, true);
    gpio_set_irq_enabled(PIN_EXP_INT, GPIO_IRQ_EDGE_FALL, true);
    irq_set_enabled(IO_IRQ_BANK0, true);
}

bool hal_exp_present(void)
{
    hook_pins();
    return !gpio_get(PIN_EXP_DET);
}

void hal_exp_power(bool on)
{
    hook_pins();
    if (!on) {
        hal_exp_uart_close();
        pin_float(PIN_EXP_CS);
    }
    if (on == s_powered) {
        return;
    }
    if (!tca8418_gpio_write(TCA_EXP_PWR_EN, on) && on) {
        LOG_W(TAG, "EXP_3V3 cannot be switched yet (TCA8418 driver: Phase 1)");
    }
    s_powered = on;
    if (on) {
        vTaskDelay(pdMS_TO_TICKS(SETTLE_MS));
        gpio_init(PIN_EXP_CS); /* SPI deselected while the module is up */
        gpio_set_dir(PIN_EXP_CS, GPIO_OUT);
        gpio_put(PIN_EXP_CS, 1);
    }
}

/* ---- ID EEPROM ------------------------------------------------------------------------- */

int hal_exp_read_id(uint8_t *buf, int len)
{
    if (!s_powered) {
        return -1;
    }
    if (!s_i2c_ready) { /* shared bus; Phase 1 drivers will use the same setup */
        i2c_init(I2C_INST, I2C_HZ);
        gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_I2C);
        gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_I2C);
        s_i2c_ready = true;
    }
    uint8_t addr = 0;
    if (i2c_write_timeout_us(I2C_INST, I2C_ADDR_ID_EEPROM, &addr, 1, true, I2C_TIMEOUT) != 1) {
        return -1;
    }
    int n = len < HAL_EXP_ID_SIZE ? len : HAL_EXP_ID_SIZE;
    int got = i2c_read_timeout_us(I2C_INST, I2C_ADDR_ID_EEPROM, buf, (size_t)n, false,
                                  I2C_TIMEOUT * 4);
    return got == n ? n : -1;
}

/* ---- UART ------------------------------------------------------------------------------ */

static void uart_irq(void)
{
    while (uart_is_readable(UART_INST)) {
        uint8_t c = (uint8_t)uart_getc(UART_INST);
        if (s_rx_head - s_rx_tail < sizeof(s_rx)) {
            s_rx[s_rx_head % sizeof(s_rx)] = c;
            s_rx_head++;
        } /* else: dropped; the bridge protocol's CRC catches it */
    }
    if (s_rx_head != s_rx_tail && !s_rx_posted) {
        s_rx_posted = true;
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_UART, (int)(s_rx_head - s_rx_tail));
    }
    while (uart_is_writable(UART_INST) && s_tx_tail != s_tx_head) {
        uart_putc_raw(UART_INST, (char)s_tx[s_tx_tail % sizeof(s_tx)]);
        s_tx_tail++;
    }
    if (s_tx_tail == s_tx_head) {
        uart_set_irqs_enabled(UART_INST, true, false); /* nothing left to send */
    }
}

bool hal_exp_uart_open(uint32_t baud)
{
    if (!s_powered || baud == 0) {
        return false;
    }
    if (s_uart_on) {
        uart_set_baudrate(UART_INST, baud);
        return true;
    }
    s_rx_head = s_rx_tail = s_tx_head = s_tx_tail = 0;
    s_rx_posted = false;
    uart_init(UART_INST, baud);
    uart_set_format(UART_INST, 8, 1, UART_PARITY_NONE);
    uart_set_fifo_enabled(UART_INST, true);
    gpio_set_function(PIN_EXP_UART_TX, GPIO_FUNC_UART);
    gpio_set_function(PIN_EXP_UART_RX, GPIO_FUNC_UART);
    irq_set_exclusive_handler(UART_IRQ, uart_irq);
    irq_set_enabled(UART_IRQ, true);
    uart_set_irqs_enabled(UART_INST, true, false);
    s_uart_on = true;
    return true;
}

void hal_exp_uart_close(void)
{
    if (!s_uart_on) {
        return;
    }
    uart_set_irqs_enabled(UART_INST, false, false);
    irq_set_enabled(UART_IRQ, false);
    irq_remove_handler(UART_IRQ, uart_irq);
    uart_deinit(UART_INST);
    pin_float(PIN_EXP_UART_TX);
    pin_float(PIN_EXP_UART_RX);
    s_uart_on = false;
}

int hal_exp_uart_write(const uint8_t *data, int len)
{
    if (!s_uart_on) {
        return 0;
    }
    int n = 0;
    uint32_t st = hal_critical_enter();
    while (n < len && s_tx_head - s_tx_tail < sizeof(s_tx)) {
        s_tx[s_tx_head % sizeof(s_tx)] = data[n++];
        s_tx_head++;
    }
    hal_critical_exit(st);
    if (n > 0) {
        uart_set_irqs_enabled(UART_INST, true, true);
        irq_set_pending(UART_IRQ); /* starts the first bytes */
    }
    return n;
}

int hal_exp_uart_read(uint8_t *buf, int cap)
{
    int n = 0;
    uint32_t st = hal_critical_enter();
    while (n < cap && s_rx_tail != s_rx_head) {
        buf[n++] = s_rx[s_rx_tail % sizeof(s_rx)];
        s_rx_tail++;
    }
    if (s_rx_tail == s_rx_head) {
        s_rx_posted = false; /* the next byte posts again */
    }
    hal_critical_exit(st);
    return n;
}
