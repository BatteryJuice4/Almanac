/*
 * i2s.c — I2S out for an audio DAC part (port_i2s_*, hal/port.h): a PIO state machine
 * (i2s_out.pio) fed by two DMA channels, each playing one half of the caller's ring and
 * starting the other when it is done. Its interrupt points the finished channel back at its
 * half and tells the part, which fills that half again while the other one plays.
 *
 * The clock divider is fractional (150 MHz / 3.072 MHz for 48 kHz), so BCLK has a little
 * jitter; the TLV320DAC3100's PLL runs from it (docs/audio-out.md). Check it on hardware.
 *
 * UNTESTED ON HARDWARE.
 */
#include "hal.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "i2s_out.pio.h"
#include "port.h"

#define TAG "i2s"

static bool s_open;
static PIO s_pio;
static uint s_sm, s_offset;
static int s_ch[2] = {-1, -1};
static int s_pins[3];
static const int16_t *s_half[2];
static unsigned s_words; /* in each half */
static void (*s_cb)(int which);

static void dma_irq(void)
{
    if (!s_open) {
        return;
    }
    for (int i = 0; i < 2; i++) {
        if (dma_channel_get_irq1_status((uint)s_ch[i])) {
            dma_channel_acknowledge_irq1((uint)s_ch[i]);
            dma_channel_set_read_addr((uint)s_ch[i], s_half[i], false);
            s_cb(i);
        }
    }
}

static void config_channel(int i)
{
    dma_channel_config c = dma_channel_get_default_config((uint)s_ch[i]);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);
    channel_config_set_dreq(&c, pio_get_dreq(s_pio, s_sm, true));
    channel_config_set_chain_to(&c, (uint)s_ch[i ^ 1]);
    dma_channel_configure((uint)s_ch[i], &c, &s_pio->txf[s_sm], s_half[i], s_words, false);
}

bool port_i2s_open(int bclk, int lrclk, int data, uint32_t rate, int16_t *ring, unsigned frames,
                   void (*half)(int which))
{
    if (s_open || lrclk != bclk + 1 || !ring || frames < 4 || (frames & 1) || !half || !rate) {
        return false;
    }
    int lo = bclk < data ? bclk : data, hi = lrclk > data ? lrclk : data;
    if (!pio_claim_free_sm_and_add_program_for_gpio_range(&i2s_out_program, &s_pio, &s_sm,
                                                          &s_offset, (uint)lo,
                                                          (uint)(hi - lo + 1), true)) {
        LOG_E(TAG, "no free PIO state machine");
        return false;
    }
    s_ch[0] = dma_claim_unused_channel(false);
    s_ch[1] = dma_claim_unused_channel(false);
    if (s_ch[0] < 0 || s_ch[1] < 0) {
        LOG_E(TAG, "no free DMA channels");
        for (int i = 0; i < 2; i++) {
            if (s_ch[i] >= 0) {
                dma_channel_unclaim((uint)s_ch[i]);
                s_ch[i] = -1;
            }
        }
        pio_remove_program_and_unclaim_sm(&i2s_out_program, s_pio, s_sm, s_offset);
        return false;
    }
    s_pins[0] = bclk;
    s_pins[1] = lrclk;
    s_pins[2] = data;
    s_words = frames / 2;
    s_half[0] = ring;
    s_half[1] = ring + (size_t)s_words * 2;
    s_cb = half;

    pio_sm_config c = i2s_out_program_get_default_config(s_offset);
    sm_config_set_out_pins(&c, (uint)data, 1);
    sm_config_set_sideset_pins(&c, (uint)bclk);
    sm_config_set_out_shift(&c, false, true, 32); /* MSB first, autopull 32 */
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (64.0f * (float)rate));
    for (int i = 0; i < 3; i++) {
        pio_gpio_init(s_pio, (uint)s_pins[i]);
    }
    pio_sm_set_pins_with_mask64(s_pio, s_sm, 0,
                                (1ull << data) | (1ull << bclk) | (1ull << lrclk));
    pio_sm_set_consecutive_pindirs(s_pio, s_sm, (uint)data, 1, true);
    pio_sm_set_consecutive_pindirs(s_pio, s_sm, (uint)bclk, 2, true);
    pio_sm_init(s_pio, s_sm, s_offset + i2s_out_offset_entry, &c);

    config_channel(0);
    config_channel(1);
    irq_add_shared_handler(DMA_IRQ_1, dma_irq, PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);
    dma_channel_set_irq1_enabled((uint)s_ch[0], true);
    dma_channel_set_irq1_enabled((uint)s_ch[1], true);
    irq_set_enabled(DMA_IRQ_1, true);
    s_open = true;
    dma_channel_start((uint)s_ch[0]);
    pio_sm_set_enabled(s_pio, s_sm, true);
    return true;
}

void port_i2s_close(void)
{
    if (!s_open) {
        return;
    }
    s_open = false;
    pio_sm_set_enabled(s_pio, s_sm, false);
    for (int i = 0; i < 2; i++) {
        dma_channel_set_irq1_enabled((uint)s_ch[i], false);
        /* no chaining back: the abort can't restart the other one */
        dma_channel_config c = dma_get_channel_config((uint)s_ch[i]);
        channel_config_set_chain_to(&c, (uint)s_ch[i]);
        dma_channel_set_config((uint)s_ch[i], &c, false);
    }
    for (int i = 0; i < 2; i++) {
        dma_channel_abort((uint)s_ch[i]);
        dma_channel_acknowledge_irq1((uint)s_ch[i]);
        dma_channel_unclaim((uint)s_ch[i]);
        s_ch[i] = -1;
    }
    irq_remove_handler(DMA_IRQ_1, dma_irq);
    pio_remove_program_and_unclaim_sm(&i2s_out_program, s_pio, s_sm, s_offset);
    for (int i = 0; i < 3; i++) {
        port_pin(s_pins[i], PORT_FLOAT);
    }
}
