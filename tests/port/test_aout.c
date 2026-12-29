/*
 * test_aout.c — the codec part (drivers/audio_tlv320dac3100.c) on the PC port, with a
 * TLV320DAC3100 simulated here from what goes over I2C, and I2S played by port_fake.c.
 */
#include <string.h>

#include "boot.h"
#include "drivers/drv.h"
#include "hal.h"
#include "os/evt.h"
#include "pins.h"
#include "port.h"
#include "port_fake.h"
#include "unit/test.h"

extern const drv_t drv_audio_tlv320dac3100;

static struct {
    uint8_t reg[4][128];
    int page;
    bool jack;
} c;

static int codec(const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx)
{
    if (!fake_pin_is(PIN_AOUT_EN) || !fake_pin_is(PIN_AOUT_RST)) {
        return -1; /* unpowered or in reset: no answer */
    }
    uint8_t r = tx[0];
    for (size_t i = 1; i < ntx; i++, r++) {
        if (r == 0) {
            c.page = tx[i] & 3;
        } else if (c.page == 0 && r == 1 && (tx[i] & 1)) {
            memset(c.reg, 0, sizeof(c.reg));
        } else {
            c.reg[c.page][r & 127] = tx[i];
        }
    }
    for (size_t i = 0; i < nrx; i++) {
        uint8_t v = c.reg[c.page][(tx[0] + i) & 127];
        if (c.page == 1 && (tx[0] == 40 || tx[0] == 42)) {
            v |= 1;
        }
        if (c.page == 0 && tx[0] == 46) {
            v = c.jack ? 0x10 : 0;
        }
        rx[i] = v;
    }
    return 0;
}

/* Waits up to 2 s for an EVT_AOUT `id` from the part's task (other events are dropped). */
static bool wait_for(int id, int *value)
{
    for (int i = 0; i < 100; i++) {
        evt_t e;
        evt_get(&e, 20);
        if (e.type == EVT_AOUT && e.ctl.id == id) {
            if (value) {
                *value = e.ctl.value;
            }
            return true;
        }
    }
    return false;
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    fake_board_start();
    g_fake_i2c = codec;
    g_fake_i2c_addr = I2C_ADDR_DAC3100;
    evt_init();
    hal_common_init();
    drv_start_all();
    CHECK(drv_present(&drv_audio_tlv320dac3100));
    CHECK_EQ(hal_aout_caps(), HAL_AOUT_SPEAKER | HAL_AOUT_JACK);
    CHECK(!hal_aout_jack_in());
    CHECK_EQ(c.reg[0][51], 0x14); /* GPIO1 = INT1 */

    /* Headphones in: the codec pulses INT1 */
    c.jack = true;
    fake_pin_drive(PIN_AOUT_INT, FAKE_HIGH);
    fake_pin_drive(PIN_AOUT_INT, FAKE_LOW);
    int v = -1;
    CHECK(wait_for(HAL_AOUT_EV_JACK, &v));
    CHECK_EQ(v, 1);
    CHECK(hal_aout_jack_in());

    /* Play to the headphones: I2S at 48 kHz, the codec's PLL from BCLK */
    CHECK(hal_aout_start(HAL_AOUT_JACK));
    CHECK_EQ(g_fake_i2s_rate, 48000);
    CHECK(c.reg[0][5] & 0x80);
    CHECK_EQ(c.reg[0][4], 0x07);
    CHECK_EQ(c.reg[1][31] & 0xC0, 0xC0);
    CHECK(!(c.reg[1][32] & 0x80));
    int room = hal_aout_room();
    CHECK(room > 1000);
    static int16_t tone[4096 * 2];
    for (int i = 0; i < 4096; i++) {
        tone[i * 2] = tone[i * 2 + 1] = (int16_t)((i & 32) ? 8000 : -8000);
    }
    int took = hal_aout_write(tone, 4096);
    CHECK_EQ(took, room);
    CHECK_EQ(hal_aout_room(), 0);
    fake_i2s_run(4);
    CHECK_EQ(hal_aout_played(), 4 * 256);
    CHECK(g_fake_i2s_sum > 0);
    CHECK_EQ(hal_aout_room(), 4 * 256);
    CHECK(wait_for(HAL_AOUT_EV_ROOM, NULL));
    /* Running dry plays silence, and the count stops */
    fake_i2s_run(40);
    CHECK_EQ(hal_aout_played(), (uint32_t)took);

    hal_aout_volume(100);
    CHECK_EQ(c.reg[0][65], 0x00);
    hal_aout_volume(0);
    CHECK_EQ(c.reg[0][64], 0x0C);

    hal_aout_stop();
    CHECK_EQ(g_fake_i2s_rate, 0);
    CHECK(!(c.reg[0][5] & 0x80));
    CHECK(!(c.reg[0][63] & 0xC0));
    CHECK_EQ(hal_aout_write(tone, 10), 0);

    /* The speaker */
    CHECK(hal_aout_start(HAL_AOUT_SPEAKER));
    CHECK(c.reg[1][32] & 0x80);
    hal_aout_stop();

    /* Alert tones on the speaker (port/common/tones.c): made as samples, heard, let go */
    CHECK_EQ(hal_tone_outs(), HAL_TONE_SPEAKER); /* no buzzer on this device */
    CHECK(hal_features() & HAL_FEAT(PDA_FEAT_SOUND));
    hal_tone_out(HAL_TONE_SPEAKER, 80);
    static const hal_tone_t beep[] = {{2000, 30, false}, {0, 10, false}, {3000, 30, false}};
    g_fake_i2s_sum = 0;
    hal_tones(beep, 3, 1);
    bool started = false;
    for (int i = 0; i < 100 && !started; i++) {
        port_sleep_ms(5);
        started = g_fake_i2s_rate == 48000 && (c.reg[1][32] & 0x80); /* the speaker, set up */
    }
    CHECK(started);
    bool ended = false;
    for (int i = 0; i < 400 && !ended; i++) {
        fake_i2s_run(1);
        port_sleep_ms(1);
        ended = g_fake_i2s_rate == 0; /* all heard: the codec let go by itself */
    }
    CHECK(ended);
    CHECK(g_fake_i2s_sum > 0);
    CHECK(hal_aout_played() >= 70 * 48); /* 70 ms of the row, silence included */
    /* A lasting one is stopped at once, and the codec is free for the OS's sound after */
    static const hal_tone_t lasting[] = {{1000, 20000, false}};
    hal_tones(lasting, 1, 1);
    started = false;
    for (int i = 0; i < 100 && !started; i++) {
        port_sleep_ms(5);
        started = g_fake_i2s_rate == 48000;
    }
    CHECK(started);
    hal_tones_free();
    CHECK_EQ(g_fake_i2s_rate, 0);
    CHECK(hal_aout_start(HAL_AOUT_SPEAKER));
    hal_aout_stop();

    /* Turning off cuts its power and holds it in reset */
    CHECK(drv_off_prepare());
    CHECK(!fake_pin_is(PIN_AOUT_EN));
    CHECK(!fake_pin_is(PIN_AOUT_RST));
    drv_off_undo();
    CHECK(fake_pin_is(PIN_AOUT_EN));
    CHECK_EQ(c.reg[0][51], 0x14);
    fflush(stdout);
    if (g_test_failures) {
        fprintf(stderr, "%d failure(s)\n", g_test_failures);
    } else {
        printf("ok\n");
    }
    fflush(stdout);
    _Exit(g_test_failures != 0); /* the parts' tasks never end */
}
