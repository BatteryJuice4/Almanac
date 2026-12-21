/*
 * ir_pio.c — infrared send and learn (hal.h) on two PIO state machines.
 *
 * pins.h:
 *   PIN_IR_TX         out                   the LED's transistor, high = on
 *   PIN_IR_RX         in                    the receiver's output, low = light seen
 *   PIN_IR_RX_PWR     out                   powers the receiver
 *   PIN_IR_LED_EN     out?                  the LED's supply, turned on to send (Rev 0's load switch)
 *   PIN_IRDA_TX       out?                  only compared: the same pin as PIN_IR_TX means shared
 *
 * The LED pin may be IrDA's TXD too (Rev 0: PIN_IRDA_TX == PIN_IR_TX, the TFDU4101 ignores TXD
 * while shut down). Then the PIO takes the pin only to send, never while IrDA is on (refused),
 * and IrDA turns the LED's supply off when it takes the pin. The supply stays on between sends
 * (the switch draws 0.5 µA on, TPS22917 data sheet), off again once IrDA is used.
 *
 * UNTESTED ON HARDWARE (no board or IR parts yet). Written against the pico-sdk 2.3.1
 * PIO API and the Vishay TSOP382xx datasheet (active-low output with an internal
 * pull-up, ~0.35 mA supply typical, 0.45 mA max; supply via an RC filter).
 *
 * Send: hal_ir_send() copies the code; an interrupt on "TX FIFO not full" feeds the
 * ir_tx program one word per mark or space (carrier periods), so nothing busy-waits and
 * no DMA buffer is needed. The SM runs at 8x the carrier (ir.pio).
 *
 * Learn: the receiver is powered from PIN_IR_RX_PWR only while learning (CLAUDE.md §3).
 * The ir_rx program times marks and spaces in microseconds; an interrupt on "RX FIFO
 * not empty" collects them, and a space longer than HAL_IR_GAP_US ends the code: it is
 * copied out and EVT_IR posted. While the receiver is off its output pin has no pulls,
 * so the unpowered receiver is not fed through its pull-up.
 *
 * The PIO blocks and state machines are claimed on first use; a failure logs and makes
 * the calls return false / do nothing.
 */
#include <string.h>

#include "hal.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "hardware/sync.h"
#include "ir.pio.h"
#include "os/evt.h"
#include "pins.h"

#if defined(PIN_IRDA_TX) && PIN_IRDA_TX == PIN_IR_TX
#define IR_TX_SHARED 1
/* irda_pio.c's answer, or "no" in a build without it */
__attribute__((weak)) bool irda_pio_owns_tx(void)
{
    return false;
}
#endif
#include "port.h"

#define TAG "ir"

static bool s_init, s_ok;

/* Send */
static PIO s_tx_pio;
static uint s_tx_sm, s_tx_off;
static hal_ir_code_t s_tx;
static volatile uint16_t s_tx_idx;

/* Learn */
static PIO s_rx_pio;
static uint s_rx_sm, s_rx_off;
static volatile bool s_learning;
static uint16_t s_cap[HAL_IR_MAX]; /* being captured (interrupt) */
static uint16_t s_cap_n, s_cap_seen;
static hal_ir_code_t s_learned; /* last finished code */

/* ---- Interrupt ------------------------------------------------------------------------- */

static uint32_t tx_word(int i)
{
    uint32_t periods = ((uint32_t)s_tx.us[i] * s_tx.carrier + 500000u) / 1000000u;
    if (periods < 1) {
        periods = 1;
    }
    return (i % 2 == 0 ? 0x80000000u : 0) | (periods - 1);
}

static void tx_irq(void)
{
    while (s_tx_idx < s_tx.count && !pio_sm_is_tx_fifo_full(s_tx_pio, s_tx_sm)) {
        pio_sm_put(s_tx_pio, s_tx_sm, tx_word(s_tx_idx));
        s_tx_idx++;
    }
    if (s_tx_idx >= s_tx.count) {
        pio_set_irqn_source_enabled(s_tx_pio, 0, pio_get_tx_fifo_not_full_interrupt_source(s_tx_sm),
                                    false);
    }
}

static void rx_finish(void)
{
    if (s_cap_n > 0 && s_learning) {
        memcpy(s_learned.us, s_cap, s_cap_n * sizeof(s_cap[0])); /* in the interrupt */
        s_learned.count = s_cap_n;
        s_learned.carrier = 38000;
        evt_post_ctl(EVT_IR, 0, s_cap_n);
    }
    s_cap_n = 0;
    s_cap_seen = 0;
}

static void rx_irq(void)
{
    while (!pio_sm_is_rx_fifo_empty(s_rx_pio, s_rx_sm)) {
        uint32_t v = pio_sm_get(s_rx_pio, s_rx_sm);
        bool space = s_cap_seen % 2 == 1;
        if (space && v == 0xFFFFFFFFu) {
            rx_finish(); /* the gap after the last mark */
            continue;
        }
        uint32_t us = space ? (uint32_t)HAL_IR_GAP_US - v : ~v;
        if (s_cap_n < HAL_IR_MAX) {
            s_cap[s_cap_n++] = us > UINT16_MAX ? UINT16_MAX : (uint16_t)(us ? us : 1);
        }
        s_cap_seen++;
    }
}

/* Shared by both PIO lines; each part also clears its own cause (level interrupts). */
static void pio_irq(void)
{
    if (s_ok) {
        tx_irq();
        rx_irq();
    }
}

/* ---- Setup ----------------------------------------------------------------------------- */

static void hook_irq(PIO pio, uint irq_index)
{
    int irq = pio_get_irq_num(pio, irq_index);
    irq_add_shared_handler((uint)irq, pio_irq, PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);
    irq_set_enabled((uint)irq, true);
}

static bool ir_init(void)
{
    if (s_init) {
        return s_ok;
    }
    s_init = true;

    /* Receiver off, its output without pulls (see the header). */
    port_pin(PIN_IR_RX_PWR, PORT_LOW); /* a GPIO or the expander's pin (hal/port.h PORT_XPIN) */
    gpio_init(PIN_IR_RX);
    gpio_disable_pulls(PIN_IR_RX);

#ifdef PIN_IR_LED_EN
    port_pin(PIN_IR_LED_EN, PORT_LOW);
#endif
    /* LED gate low until the PIO takes it (unless IrDA has it: then it is driven already). */
#ifdef IR_TX_SHARED
    if (!irda_pio_owns_tx())
#endif
    {
        gpio_init(PIN_IR_TX);
        gpio_put(PIN_IR_TX, 0);
        gpio_set_dir(PIN_IR_TX, GPIO_OUT);
        gpio_pull_down(PIN_IR_TX);
    }

    if (!pio_claim_free_sm_and_add_program_for_gpio_range(&ir_tx_program, &s_tx_pio, &s_tx_sm,
                                                          &s_tx_off, PIN_IR_TX, 1, true) ||
        !pio_claim_free_sm_and_add_program_for_gpio_range(&ir_rx_program, &s_rx_pio, &s_rx_sm,
                                                          &s_rx_off, PIN_IR_RX, 1, true)) {
        LOG_W(TAG, "no free PIO state machine; IR disabled");
        return false;
    }

    /* TX: side-set on the LED pin, 8 SM cycles per carrier period (set per code). */
    pio_sm_config c = ir_tx_program_get_default_config(s_tx_off);
    sm_config_set_sideset_pins(&c, PIN_IR_TX);
    sm_config_set_out_shift(&c, false, false, 32); /* MSB first: bit 31 = mark flag */
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
#ifndef IR_TX_SHARED
    pio_gpio_init(s_tx_pio, PIN_IR_TX); /* shared: taken in hal_ir_send */
#endif
    pio_sm_set_consecutive_pindirs(s_tx_pio, s_tx_sm, PIN_IR_TX, 1, true);
    pio_sm_init(s_tx_pio, s_tx_sm, s_tx_off, &c);
    pio_sm_set_enabled(s_tx_pio, s_tx_sm, true);

    /* RX: input and jump pin = receiver output, 2 MHz. */
    c = ir_rx_program_get_default_config(s_rx_off);
    sm_config_set_in_pins(&c, PIN_IR_RX);
    sm_config_set_jmp_pin(&c, PIN_IR_RX);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / 2000000.0f);
    pio_sm_set_consecutive_pindirs(s_rx_pio, s_rx_sm, PIN_IR_RX, 1, false);
    pio_sm_init(s_rx_pio, s_rx_sm, s_rx_off, &c);

    s_ok = true; /* before the interrupts: pio_irq checks it */
    hook_irq(s_tx_pio, 0);
    if (s_rx_pio != s_tx_pio) {
        hook_irq(s_rx_pio, 0);
    }
    LOG_I(TAG, "ready (tx pio%u sm%u, rx pio%u sm%u)", (unsigned)PIO_NUM(s_tx_pio), s_tx_sm,
          (unsigned)PIO_NUM(s_rx_pio), s_rx_sm);
    return true;
}

/* ---- hal.h ----------------------------------------------------------------------------- */

bool hal_ir_busy(void)
{
    if (!s_ok) {
        return false;
    }
    bool stalled = s_tx_pio->fdebug & (1u << (PIO_FDEBUG_TXSTALL_LSB + s_tx_sm));
    return s_tx_idx < s_tx.count || !stalled;
}

bool hal_ir_send(const hal_ir_code_t *code)
{
    if (!code || code->count == 0 || code->count > HAL_IR_MAX || !ir_init() || hal_ir_busy()) {
        return false;
    }
#ifdef IR_TX_SHARED
    if (irda_pio_owns_tx()) {
        return false; /* the pin is IrDA's while it is on */
    }
#endif
#ifdef PIN_IR_LED_EN
    port_pin_set(PIN_IR_LED_EN, true);
#endif
#ifdef IR_TX_SHARED
    pio_gpio_init(s_tx_pio, PIN_IR_TX); /* idles low between codes */
#endif
    s_tx = *code;
    if (s_tx.carrier < 20000 || s_tx.carrier > 60000) {
        s_tx.carrier = 38000;
    }
    pio_sm_set_clkdiv(s_tx_pio, s_tx_sm, (float)clock_get_hz(clk_sys) / (s_tx.carrier * 8.0f));
    s_tx_pio->fdebug = 1u << (PIO_FDEBUG_TXSTALL_LSB + s_tx_sm); /* clear: busy until done */
    s_tx_idx = 0;
    pio_set_irqn_source_enabled(s_tx_pio, 0, pio_get_tx_fifo_not_full_interrupt_source(s_tx_sm),
                                true); /* fires at once: the FIFO is empty */
    return true;
}

void hal_ir_learn(bool on)
{
    if (!ir_init() || on == s_learning) {
        return;
    }
    if (on) {
        s_cap_n = 0;
        s_cap_seen = 0;
        port_pin_set(PIN_IR_RX_PWR, true);
        pio_gpio_init(s_rx_pio, PIN_IR_RX);
        gpio_disable_pulls(PIN_IR_RX); /* the receiver has its own pull-up */
        pio_sm_clear_fifos(s_rx_pio, s_rx_sm);
        pio_sm_restart(s_rx_pio, s_rx_sm);
        pio_sm_put(s_rx_pio, s_rx_sm, HAL_IR_GAP_US); /* timeout, kept in the OSR */
        pio_sm_exec(s_rx_pio, s_rx_sm, pio_encode_pull(false, false));
        pio_sm_exec(s_rx_pio, s_rx_sm, pio_encode_jmp(s_rx_off));
        s_learning = true;
        pio_set_irqn_source_enabled(s_rx_pio, 0,
                                    pio_get_rx_fifo_not_empty_interrupt_source(s_rx_sm), true);
        pio_sm_set_enabled(s_rx_pio, s_rx_sm, true);
        LOG_I(TAG, "receiver on");
    } else {
        pio_sm_set_enabled(s_rx_pio, s_rx_sm, false);
        pio_set_irqn_source_enabled(s_rx_pio, 0,
                                    pio_get_rx_fifo_not_empty_interrupt_source(s_rx_sm), false);
        s_learning = false;
        port_pin_set(PIN_IR_RX_PWR, false);
        gpio_init(PIN_IR_RX); /* plain input, no pulls: nothing back-powers the receiver */
        gpio_disable_pulls(PIN_IR_RX);
        LOG_I(TAG, "receiver off");
    }
}

int hal_ir_learned(hal_ir_code_t *out)
{
    uint32_t st = save_and_disable_interrupts();
    *out = s_learned;
    restore_interrupts(st);
    return out->count;
}
