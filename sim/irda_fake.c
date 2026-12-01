#include "irda_fake.h"

#include <string.h>

#include "hal.h"
#include "os/evt.h"
#include "os/irlink.h"

static bool s_power, s_view, s_posted;
static uint8_t s_rx[16384]; /* to the device */
static int s_rxn;

static irlink_t s_sam;
static uint8_t s_sam_buf[HAL_IRDA_BEAM_MAX];
static uint8_t s_dev_buf[HAL_IRDA_BEAM_MAX];
static int s_sam_result;

/* Sam's PDA sends: the device receives it if it is in view with its transceiver on. */
static void sam_tx(void *ctx, const uint8_t *wire, int len)
{
    (void)ctx;
    if (!s_view || !s_power || s_rxn + len > (int)sizeof(s_rx)) {
        return;
    }
    memcpy(s_rx + s_rxn, wire, (size_t)len);
    s_rxn += len;
    if (!s_posted) { /* set only once queued: a full queue tries again next byte */
        s_posted = evt_post_ctl(EVT_IRDA, 0, 0);
    }
}

static void sam_init(void)
{
    static bool done;
    if (!done) {
        irlink_init(&s_sam, sam_tx, NULL, s_sam_buf, sizeof(s_sam_buf), "Sam's PDA");
        done = true;
    }
}

void irda_fake_peer(bool busy)
{
    sam_init();
    irlink_stop(&s_sam);
    irlink_release(&s_sam);
    irlink_listen(&s_sam, true);
    s_sam.holding = busy; /* a beam it has not answered yet */
    s_view = true;
}

void irda_fake_away(void)
{
    s_view = false;
}

const uint8_t *irda_fake_received(int *len)
{
    *len = s_view ? irlink_received(&s_sam) : 0;
    return *len > 0 ? s_sam_buf : NULL;
}

bool irda_fake_send(const uint8_t *beam, int len)
{
    if (!s_view || len <= 0 || len > (int)sizeof(s_sam_buf)) {
        return false;
    }
    memcpy(s_sam_buf, beam, (size_t)len);
    s_sam_result = IRL_NONE;
    uint32_t now = (uint32_t)hal_time_ms();
    irlink_send(&s_sam, len, now);
    irlink_tick(&s_sam, now); /* the probe; the rest follows the device's answers */
    return true;
}

int irda_fake_result(void)
{
    return s_sam_result;
}

bool irda_fake_powered(void)
{
    return s_power;
}

/* ---- HAL ------------------------------------------------------------------------------- */

bool hal_irda_present(void)
{
    return true;
}

void hal_irda_power(bool on)
{
    s_power = on;
    if (!on) {
        s_rxn = 0;
    }
}

bool hal_irda_send(const uint8_t *data, int len)
{
    if (!s_power) {
        return false;
    }
    if (s_view) {
        sam_init();
        irlink_ev_t ev = irlink_feed(&s_sam, data, len, (uint32_t)hal_time_ms());
        if (ev == IRL_SENT || ev == IRL_BUSY || ev == IRL_TOO_BIG || ev == IRL_FAILED) {
            s_sam_result = ev;
            irlink_listen(&s_sam, true);
        }
    }
    return true;
}

int hal_irda_read(uint8_t *out, int cap)
{
    int n = s_rxn < cap ? s_rxn : cap;
    memcpy(out, s_rx, (size_t)n);
    memmove(s_rx, s_rx + n, (size_t)(s_rxn - n));
    s_rxn -= n;
    if (s_rxn == 0) {
        s_posted = false;
    }
    return n;
}

uint8_t *hal_irda_buffer(void)
{
    return s_dev_buf;
}
