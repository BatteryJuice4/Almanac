/*
 * audio_tlv320dac3100.c — the built-in speaker and headphone jack of hal.h (hal_aout_*) on a
 * TI TLV320DAC3100, through our driver (third_party/tlv320dac3100-driver, MIT): set up over
 * the shared I2C bus (port_i2c), fed 48 kHz 16-bit stereo over I2S (port_i2s_*). Any chip.
 * docs/audio-out.md.
 *
 * pins.h:
 *   I2C_ADDR_DAC3100  i2c     =0x18         fixed in the chip
 *   PIN_AOUT_EN       out?                  the codec's load switch, high = on
 *   PIN_AOUT_RST      out                   RESET, low = held in reset
 *   PIN_AOUT_INT      in                    GPIO1 = INT1: a pulse when the jack changes
 *   PIN_I2S_BCLK      i2s.bclk              bit clock
 *   PIN_I2S_LRCLK     i2s.lrclk             word clock (BCLK's pin + 1 on the RP2350)
 *   PIN_I2S_DATA      i2s.data              data to the codec's DIN
 *   AOUT_CAPS         value?  =3            HAL_AOUT_SPEAKER | HAL_AOUT_JACK: what is fitted
 *   AOUT_DAC3101      value?  =0            1: a TLV320DAC3101, two speakers in stereo (the same
 *                                           driver, dac3100_set_chip; Rev 1, user 2026-12-25)
 *
 * The codec is powered while the device is on, so the jack is watched (headset detection
 * needs AVDD, under 20 µA); its outputs, DACs and PLL only while sound plays. Turning off
 * cuts its switch, with its pins low or floating (CLAUDE.md §3 rule 5).
 *
 * Sound: the OS writes frames into a queue in PSRAM (2048 frames, 43 ms); the I2S ring is
 * two halves of 256 frames (5.3 ms each) in SRAM, refilled from the queue in the interrupt
 * at each half, with silence if the queue runs dry. A small task posts EVT_AOUT ROOM after
 * each refill and EVT_AOUT JACK when the codec's INT1 pulses.
 *
 * UNTESTED ON HARDWARE. The class-D gain and the volume curve want tuning with the speaker.
 */
#include <string.h>

#include "drivers/drv.h"
#include "hal.h"
#include "os/evt.h"
#include "pins.h"
#include "port.h"
#include "tlv320dac3100.h"

#define TAG        "aout"
#define HALF       256 /* frames in each half of the I2S ring */
#define QUEUE      2048
#define AOUT_STACK 1536

#ifndef AOUT_CAPS
#define AOUT_CAPS (HAL_AOUT_SPEAKER | HAL_AOUT_JACK)
#endif
#ifndef AOUT_DAC3101
#define AOUT_DAC3101 0
#endif

static drv_state_t start(void);
const drv_t drv_audio_tlv320dac3100 = {"sound (TLV320DAC3100)", start};

static dac3100_t s_dac;
static bool s_there, s_playing, s_jack;
static int s_volume = 70;
static port_sem_t s_wake;
static volatile bool s_jack_changed, s_room;

static int16_t s_ring[HALF * 2 * 2];        /* two halves, L R */
static int16_t PORT_BIG("aout") s_queue[QUEUE * 2];
static volatile unsigned s_head, s_tail;    /* frames written, frames taken (wrap freely) */
static volatile uint32_t s_played;

static int i2c_cb(void *ctx, uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx,
                  size_t nrx)
{
    (void)ctx;
    return port_i2c(addr, tx, ntx, rx, nrx);
}

static void wait_cb(void *ctx, unsigned ms)
{
    (void)ctx;
    port_sleep_ms(ms);
}

static const dac3100_bus_t k_bus = {NULL, i2c_cb, wait_cb};

/* ---- The interrupt: refill the half that has just gone out ----------------------------- */

static void half_done(int which)
{
    int16_t *dst = s_ring + (size_t)which * HALF * 2;
    unsigned have = s_head - s_tail, n = have < HALF ? have : HALF;
    for (unsigned i = 0; i < n; i++) {
        unsigned at = (s_tail + i) % QUEUE;
        dst[i * 2] = s_queue[at * 2];
        dst[i * 2 + 1] = s_queue[at * 2 + 1];
    }
    memset(dst + n * 2, 0, (HALF - n) * 2 * sizeof(int16_t));
    s_tail += n;
    s_played += n;
    s_room = true;
    port_sem_give(s_wake);
}

static void jack_irq(int pin)
{
    (void)pin;
    s_jack_changed = true;
    port_sem_give(s_wake);
}

static void aout_task(void *arg)
{
    (void)arg;
    for (;;) {
        port_sem_take(s_wake, PORT_FOREVER);
        if (s_jack_changed) {
            s_jack_changed = false;
            bool in = false;
            if (dac3100_jack(&s_dac, &in) == DAC3100_OK && in != s_jack) {
                s_jack = in;
                evt_post_ctl(EVT_AOUT, HAL_AOUT_EV_JACK, in);
            }
        }
        if (s_room) {
            s_room = false;
            evt_post_ctl(EVT_AOUT, HAL_AOUT_EV_ROOM, 0);
        }
    }
}

/* ---- Power ---------------------------------------------------------------------------------- */

static void codec_power(bool on)
{
#ifdef PIN_AOUT_EN
    port_pin(PIN_AOUT_EN, on ? PORT_HIGH : PORT_LOW);
#endif
    if (on) {
        port_sleep_ms(5); /* supplies up */
        port_pin(PIN_AOUT_RST, PORT_HIGH);
        port_sleep_ms(2);
    } else {
        port_pin(PIN_AOUT_RST, PORT_LOW);
        port_pin_watch_on(PIN_AOUT_INT, false);
        port_pin(PIN_AOUT_INT, PORT_FLOAT);
    }
}

static bool codec_up(void)
{
    codec_power(true);
    if (dac3100_init(&s_dac, &k_bus) != DAC3100_OK) {
        codec_power(false);
        return false;
    }
    if (AOUT_DAC3101) {
        dac3100_set_chip(&s_dac, DAC3100_CHIP_3101);
    }
    if (AOUT_CAPS & HAL_AOUT_JACK) {
        dac3100_jack_watch(&s_dac, true);
        port_pin(PIN_AOUT_INT, PORT_FLOAT);
        port_pin_watch_on(PIN_AOUT_INT, true);
        dac3100_jack(&s_dac, &s_jack);
    }
    return true;
}

static bool before_off(bool off)
{
    if (off) {
        hal_aout_stop();
        codec_power(false);
    } else {
        codec_up();
    }
    return true;
}

static drv_state_t start(void)
{
    port_pin(PIN_AOUT_RST, PORT_LOW);
    s_wake = port_sem_new();
    if (!s_wake || !port_big_ok(s_queue, sizeof(s_queue))) {
        drv_note(&drv_audio_tlv320dac3100, "no memory for it");
        return DRV_OFF;
    }
    if (AOUT_CAPS & HAL_AOUT_JACK) {
        port_pin_watch(PIN_AOUT_INT, PORT_RISES, jack_irq);
    }
    if (!codec_up()) {
        return DRV_MISSING;
    }
    drv_i2c_own(I2C_ADDR_DAC3100);
    if (!port_task("aout", aout_task, NULL, AOUT_STACK, PORT_PRIO_HIGH)) {
        codec_power(false);
        return DRV_MISSING;
    }
    drv_before_off(before_off);
    s_there = true;
    drv_note(&drv_audio_tlv320dac3100, "headphones %s", s_jack ? "in" : "out");
    return DRV_PRESENT;
}

/* ---- hal.h ------------------------------------------------------------------------------- */

int hal_aout_caps(void)
{
    return s_there ? AOUT_CAPS : 0;
}

bool hal_aout_jack_in(void)
{
    return s_there && s_jack;
}

bool hal_aout_start(int where)
{
    if (!s_there || !(where & AOUT_CAPS)) {
        return false;
    }
    hal_aout_stop();
    s_head = s_tail = 0;
    s_played = 0;
    memset(s_ring, 0, sizeof(s_ring));
    /* The codec's PLL runs from BCLK, so the clocks go first. */
    if (!port_i2s_open(PIN_I2S_BCLK, PIN_I2S_LRCLK, PIN_I2S_DATA, HAL_AOUT_RATE, s_ring,
                       HALF * 2, half_done)) {
        LOG_E(TAG, "no I2S");
        return false;
    }
    if (dac3100_clock(&s_dac, HAL_AOUT_RATE, 32) != DAC3100_OK ||
        dac3100_start(&s_dac, where == HAL_AOUT_JACK ? DAC3100_HEADPHONES : DAC3100_SPEAKER) !=
            DAC3100_OK) {
        LOG_E(TAG, "the codec would not start");
        port_i2s_close();
        return false;
    }
    dac3100_volume(&s_dac, s_volume);
    s_playing = true;
    return true;
}

int hal_aout_room(void)
{
    return s_playing ? (int)(QUEUE - (s_head - s_tail)) : 0;
}

int hal_aout_write(const int16_t *lr, int frames)
{
    if (!s_playing || frames <= 0) {
        return 0;
    }
    int room = hal_aout_room(), n = frames < room ? frames : room;
    unsigned head = s_head;
    for (int i = 0; i < n; i++) {
        unsigned at = (head + (unsigned)i) % QUEUE;
        s_queue[at * 2] = lr[i * 2];
        s_queue[at * 2 + 1] = lr[i * 2 + 1];
    }
    s_head = head + (unsigned)n; /* after the copy: the interrupt reads up to here */
    return n;
}

uint32_t hal_aout_played(void)
{
    return s_played;
}

void hal_aout_volume(int volume)
{
    s_volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    if (s_playing) {
        dac3100_volume(&s_dac, s_volume);
    }
}

void hal_aout_stop(void)
{
    if (!s_playing) {
        return;
    }
    s_playing = false;
    dac3100_stop(&s_dac); /* needs BCLK until the PLL is down */
    port_i2s_close();
}
