/*
 * irda_pio.c — IrDA SIR at 115.2 kbit/s (hal_irda_*) through a Vishay TFDU4101 on
 * PIN_IRDA_TX/RX/SD, encoded and decoded by two PIO state machines (irda.pio). The beam
 * buffer itself is in PSRAM (hal_irda_buffer, port/common/areas.c).
 *
 * pins.h:
 *   PIN_IRDA_TX       out                   TXD, high = LED on
 *   PIN_IRDA_RX       in                    RXD
 *   PIN_IRDA_SD       out                   SD, high = off (the board pulls it up)
 *   PIN_IR_TX         out?                  only compared: the same pin as PIN_IRDA_TX means shared
 *   PIN_IR_LED_EN     out?                  turned off while IrDA has TXD, when TXD is also the
 *                                           remote-control LED's pin (Rev 0, ir_pio.c)
 *
 * From the TFDU4101 datasheet (Rev. 2.5, 2024-04):
 *   - SD high = shut down (< 1 µA). The board pulls SD up (100 kΩ) so the transceiver is off
 *     while the pin floats at boot; this file drives it high when off, low when on. The
 *     receiver needs 100-500 µs to start; a frame lost meanwhile is sent again (irlink).
 *   - TXD high = LED on; the chip stops the LED if TXD stays high over 50 µs. Our pulses are
 *     1.63 µs (3/16 of a bit). The pin is driven low (SIO) whenever the PIO does not own it.
 *   - RXD: a low pulse of 1.7-3 µs per light pulse; in shutdown it floats with a 500 kΩ
 *     pull-up to VCC1 (always powered, so nothing is fed backwards). RXD echoes our own
 *     transmission ("echo-on"), so the decoder is stopped while sending and for
 *     ECHO_GUARD_US after the last byte (latency up to 150 µs), then restarted.
 *
 * Bytes received go into a ring buffer from the decoder's interrupt, which posts EVT_IRDA
 * once until hal_irda_read() drains it. Bytes sent go through another ring, fed to the
 * encoder from its "TX FIFO not full" interrupt. Nothing busy-waits; an alarm restarts the
 * decoder after sending. Both rings: about 2 KB of SRAM.
 *
 * It can't be asked whether it is there: a device whose board may be missing says what it
 * needs (PDA_PART_NEEDS, devices/rev0/device.cmake), and then it is not set up and
 * hal_irda_present() is false.
 *
 * UNTESTED ON HARDWARE.
 */
#include <string.h>

#include "drivers/drv.h"
#include "hal.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "hardware/sync.h"
#include "irda.pio.h"
#include "os/evt.h"
#include "pico/time.h"
#include "pins.h"
#include "port.h"

#define TAG "irda"

#define RING          1024 /* each way; a power of two */
#define BYTE_US       ((10u * 1000000u + HAL_IRDA_BAUD - 1) / HAL_IRDA_BAUD) /* 87 µs */
#define ECHO_GUARD_US 200

static bool s_ok, s_on;
static PIO s_pio_tx, s_pio_rx;
static uint s_sm_tx, s_sm_rx, s_off_tx, s_off_rx;

static uint8_t s_rx[RING];
static volatile uint32_t s_rx_head, s_rx_tail; /* head: interrupt, tail: reader */
static volatile bool s_posted;

static uint8_t s_tx[RING];
static volatile uint32_t s_tx_head, s_tx_tail; /* head: sender, tail: interrupt */
static volatile bool s_sending;
static alarm_id_t s_alarm;

/* ---- Interrupts ------------------------------------------------------------------------ */

static void rx_start(void)
{
    pio_sm_set_enabled(s_pio_rx, s_sm_rx, false);
    pio_sm_clear_fifos(s_pio_rx, s_sm_rx);
    pio_sm_restart(s_pio_rx, s_sm_rx);
    pio_sm_exec(s_pio_rx, s_sm_rx, pio_encode_jmp(s_off_rx)); /* from the top: wait for a start */
    pio_sm_set_enabled(s_pio_rx, s_sm_rx, s_on);
}

static int64_t echo_over(alarm_id_t id, void *user)
{
    (void)id;
    (void)user;
    s_alarm = 0;
    if (s_tx_head == s_tx_tail) { /* nothing more queued meanwhile */
        s_sending = false;
        rx_start();
    }
    return 0;
}

static void tx_irq(void)
{
    if (!s_sending) {
        return;
    }
    while (s_tx_tail != s_tx_head && !pio_sm_is_tx_fifo_full(s_pio_tx, s_sm_tx)) {
        pio_sm_put(s_pio_tx, s_sm_tx, s_tx[s_tx_tail % RING]);
        s_tx_tail++;
    }
    if (s_tx_tail == s_tx_head) {
        pio_set_irqn_source_enabled(s_pio_tx, 0, pio_get_tx_fifo_not_full_interrupt_source(s_sm_tx),
                                    false);
        /* The FIFO's bytes and the one being sent, then the echo's latency. */
        uint32_t left = pio_sm_get_tx_fifo_level(s_pio_tx, s_sm_tx) + 1u;
        if (s_alarm) {
            cancel_alarm(s_alarm);
        }
        s_alarm = add_alarm_in_us(left * BYTE_US + ECHO_GUARD_US, echo_over, NULL, true);
    }
}

static void rx_irq(void)
{
    while (!pio_sm_is_rx_fifo_empty(s_pio_rx, s_sm_rx)) {
        uint8_t b = (uint8_t)(pio_sm_get(s_pio_rx, s_sm_rx) >> 24);
        if (s_sending || s_rx_head - s_rx_tail >= RING) {
            continue; /* our own echo, or no room: irlink sends it again */
        }
        s_rx[s_rx_head % RING] = b;
        __dmb();
        s_rx_head++;
        if (!s_posted) { /* set only once queued: a full queue tries again next byte */
            s_posted = evt_post_ctl(EVT_IRDA, 0, 0);
        }
    }
}

static void pio_irq(void)
{
    if (s_ok) {
        tx_irq();
        rx_irq();
    }
}

static void hook_irq(PIO pio)
{
    uint irq = (uint)pio_get_irq_num(pio, 0);
    irq_add_shared_handler(irq, pio_irq, PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);
    irq_set_enabled(irq, true);
}

/* ---- Setup ----------------------------------------------------------------------------- */

static drv_state_t start(void);

/* ir_pio.c asks before it takes a TXD it shares with the remote-control LED. */
bool irda_pio_owns_tx(void)
{
    return s_on;
}
const drv_t drv_irda_pio = {"IrDA (TFDU4101)", start};

static drv_state_t start(void)
{
    port_pin(PIN_IRDA_SD, PORT_HIGH); /* shut down (the board's pull-up agrees); maybe the expander's */
    gpio_init(PIN_IRDA_TX); /* LED off */
    gpio_put(PIN_IRDA_TX, 0);
    gpio_set_dir(PIN_IRDA_TX, GPIO_OUT);
    gpio_init(PIN_IRDA_RX);
    gpio_disable_pulls(PIN_IRDA_RX); /* the transceiver drives it, or pulls it up */
    /* GP32-34 need a PIO whose GPIO window is 16-47; the SDK picks one. */
    if (!pio_claim_free_sm_and_add_program_for_gpio_range(&irda_tx_program, &s_pio_tx, &s_sm_tx,
                                                          &s_off_tx, PIN_IRDA_TX, 1, true) ||
        !pio_claim_free_sm_and_add_program_for_gpio_range(&irda_rx_program, &s_pio_rx, &s_sm_rx,
                                                          &s_off_rx, PIN_IRDA_RX, 1, true)) {
        drv_note(&drv_irda_pio, "no free PIO state machine: off");
        return DRV_MISSING;
    }
    float clk = (float)clock_get_hz(clk_sys);

    pio_sm_config c = irda_tx_program_get_default_config(s_off_tx);
    sm_config_set_sideset_pins(&c, PIN_IRDA_TX);
    sm_config_set_out_shift(&c, true, false, 32); /* LSB first */
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c, clk / (16.0f * HAL_IRDA_BAUD));
    pio_sm_set_pins_with_mask(s_pio_tx, s_sm_tx, 0,
                              1u << (PIN_IRDA_TX - pio_get_gpio_base(s_pio_tx)));
    pio_sm_set_consecutive_pindirs(s_pio_tx, s_sm_tx, PIN_IRDA_TX, 1, true);
    pio_sm_init(s_pio_tx, s_sm_tx, s_off_tx, &c);

    c = irda_rx_program_get_default_config(s_off_rx);
    sm_config_set_in_pins(&c, PIN_IRDA_RX);
    sm_config_set_jmp_pin(&c, PIN_IRDA_RX);
    sm_config_set_in_shift(&c, true, true, 8); /* LSB first, a push every byte */
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
    sm_config_set_clkdiv(&c, clk / (32.0f * HAL_IRDA_BAUD));
    pio_sm_set_consecutive_pindirs(s_pio_rx, s_sm_rx, PIN_IRDA_RX, 1, false);
    pio_sm_init(s_pio_rx, s_sm_rx, s_off_rx, &c);
    pio_set_irqn_source_enabled(s_pio_rx, 0, pio_get_rx_fifo_not_empty_interrupt_source(s_sm_rx),
                                true);

    s_ok = true;
    hook_irq(s_pio_tx);
    if (s_pio_rx != s_pio_tx) {
        hook_irq(s_pio_rx);
    }
    LOG_I(TAG, "ready (tx pio%u sm%u, rx pio%u sm%u)", (unsigned)PIO_NUM(s_pio_tx), s_sm_tx,
          (unsigned)PIO_NUM(s_pio_rx), s_sm_rx);
    drv_note(&drv_irda_pio, "GP%d-%d on PIO, SD pin %d", PIN_IRDA_TX, PIN_IRDA_RX, PIN_IRDA_SD);
    return DRV_UNSEEN; /* it has no ID to ask for */
}

/* ---- hal.h ----------------------------------------------------------------------------- */

bool hal_irda_present(void)
{
    return s_ok;
}

void hal_irda_power(bool on)
{
    if (!s_ok || on == s_on) {
        return;
    }
    s_on = on;
    if (on) {
#if defined(PIN_IR_TX) && PIN_IR_TX == PIN_IRDA_TX && defined(PIN_IR_LED_EN)
        port_pin_set(PIN_IR_LED_EN, false); /* the remote LED stays dark while we send */
#endif
        pio_gpio_init(s_pio_tx, PIN_IRDA_TX); /* the encoder owns TXD (idles low) */
        pio_gpio_init(s_pio_rx, PIN_IRDA_RX);
        gpio_disable_pulls(PIN_IRDA_RX);
        pio_sm_set_enabled(s_pio_tx, s_sm_tx, true);
        port_pin_set(PIN_IRDA_SD, false);
        rx_start();
        return;
    }
    if (s_alarm) {
        cancel_alarm(s_alarm);
        s_alarm = 0;
    }
    pio_set_irqn_source_enabled(s_pio_tx, 0, pio_get_tx_fifo_not_full_interrupt_source(s_sm_tx),
                                false);
    s_sending = false;
    s_tx_tail = s_tx_head;
    pio_sm_set_enabled(s_pio_tx, s_sm_tx, false);
    pio_sm_set_enabled(s_pio_rx, s_sm_rx, false);
    pio_sm_clear_fifos(s_pio_tx, s_sm_tx);
    pio_sm_restart(s_pio_tx, s_sm_tx);
    pio_sm_exec(s_pio_tx, s_sm_tx, pio_encode_jmp(s_off_tx));
    gpio_set_function(PIN_IRDA_TX, GPIO_FUNC_SIO); /* driven low (gpio_put above) */
    gpio_set_function(PIN_IRDA_RX, GPIO_FUNC_SIO);
    port_pin_set(PIN_IRDA_SD, true);
    s_rx_tail = s_rx_head;
    s_posted = false;
}

bool hal_irda_send(const uint8_t *data, int len)
{
    if (!s_on || len <= 0 || (uint32_t)len > RING - (s_tx_head - s_tx_tail)) {
        return false;
    }
    for (int i = 0; i < len; i++) {
        s_tx[(s_tx_head + (uint32_t)i) % RING] = data[i];
    }
    __dmb();
    s_tx_head += (uint32_t)len;
    if (!s_sending) {
        s_sending = true;
        pio_sm_set_enabled(s_pio_rx, s_sm_rx, false); /* deaf to our own echo */
    }
    pio_set_irqn_source_enabled(s_pio_tx, 0, pio_get_tx_fifo_not_full_interrupt_source(s_sm_tx),
                                true);
    return true;
}

int hal_irda_read(uint8_t *out, int cap)
{
    s_posted = false; /* bytes arriving from now on post again */
    __dmb();
    int n = 0;
    while (n < cap && s_rx_tail != s_rx_head) {
        out[n++] = s_rx[s_rx_tail % RING];
        s_rx_tail++;
    }
    return n;
}
