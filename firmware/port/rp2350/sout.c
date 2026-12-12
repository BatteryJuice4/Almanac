/*
 * sout.c — the one-way serial bus memory LCDs are written over (port_sout_*, hal/port.h):
 * a PIO state machine clocks bytes out LSB first (serial_out.pio), fed by DMA, whose
 * interrupt gives a signal, so the calling task sleeps while a frame goes out.
 *
 * UNTESTED ON HARDWARE.
 */
#include "hal.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "port.h"
#include "serial_out.pio.h"

#define TAG "sout"

static bool s_ready, s_in_flight;
static PIO s_pio;
static uint s_sm, s_dma; /* valid once s_ready */
static port_sem_t s_done;

static void dma_irq(void)
{
    if (s_ready && dma_channel_get_irq1_status(s_dma)) {
        dma_channel_acknowledge_irq1(s_dma);
        port_sem_give(s_done);
    }
}

bool port_sout_open(int clk, int data, uint32_t hz)
{
    if (s_ready) {
        return true;
    }
    s_done = port_sem_new();
    uint offset, lo = (uint)(clk < data ? clk : data);
    uint span = (uint)(clk < data ? data - clk : clk - data) + 1;
    if (!s_done || !pio_claim_free_sm_and_add_program_for_gpio_range(
                       &serial_out_program, &s_pio, &s_sm, &offset, lo, span, true)) {
        LOG_E(TAG, "no free PIO state machine");
        return false;
    }
    int ch = dma_claim_unused_channel(false);
    if (ch < 0) {
        LOG_E(TAG, "no free DMA channel");
        return false;
    }
    s_dma = (uint)ch;

    /* data = out pin, clk = side-set pin; both start low. */
    pio_sm_config c = serial_out_program_get_default_config(offset);
    sm_config_set_out_pins(&c, (uint)data, 1);
    sm_config_set_sideset_pins(&c, (uint)clk);
    sm_config_set_out_shift(&c, true, true, 8); /* right shift = LSB first, autopull 8 */
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (4.0f * (float)hz));
    pio_gpio_init(s_pio, (uint)data);
    pio_gpio_init(s_pio, (uint)clk);
    pio_sm_set_pins_with_mask64(s_pio, s_sm, 0, (1ull << data) | (1ull << clk));
    pio_sm_set_consecutive_pindirs(s_pio, s_sm, (uint)data, 1, true);
    pio_sm_set_consecutive_pindirs(s_pio, s_sm, (uint)clk, 1, true);
    pio_sm_init(s_pio, s_sm, offset, &c);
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
    s_ready = true;
    return true;
}

/* Wait for the DMA transfer in flight, if any. */
static void dma_wait(void)
{
    if (s_in_flight) {
        if (!port_sem_take(s_done, 100)) {
            LOG_E(TAG, "a transfer timed out");
            dma_channel_abort(s_dma);
        }
        s_in_flight = false;
    }
}

void port_sout_send(const uint8_t *data, size_t n)
{
    dma_wait();
    port_sem_take(s_done, 0); /* drop a stale give */
    s_in_flight = true;
    dma_channel_transfer_from_buffer_now(s_dma, data, (uint32_t)n);
}

/* After the DMA the PIO still has at most 8 FIFO bytes plus the OSR: about 35 us at 2 MHz,
 * so this short spin is the end of a frame, not a poll loop. */
void port_sout_wait(void)
{
    dma_wait();
    uint32_t stall = 1u << (PIO_FDEBUG_TXSTALL_LSB + s_sm);
    s_pio->fdebug = stall; /* clear, then wait for the SM to stall on an empty FIFO */
    while (!pio_sm_is_tx_fifo_empty(s_pio, s_sm) || !(s_pio->fdebug & stall)) {
        tight_loop_contents();
    }
}
