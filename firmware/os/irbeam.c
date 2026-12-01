/*
 * irbeam.c — beaming over infrared (irbeam.h).
 */
#include "os/irbeam.h"

#include <string.h>

#include "hal.h"
#include "os/beam.h"
#include "os/bt.h"

#define TAG "irbeam"

_Static_assert(HAL_IRDA_BEAM_MAX >= HAL_BT_BEAM_MAX, "an IR beam holds any beam");

static irlink_t s_link;
static bool s_on;
static irlink_ev_t s_result;

static void tx(void *ctx, const uint8_t *wire, int len)
{
    (void)ctx;
    hal_irda_send(wire, len);
}

static uint32_t now_ms(void)
{
    return (uint32_t)hal_time_ms();
}

bool irbeam_present(void)
{
    return s_on;
}

void irbeam_start(void)
{
    uint8_t *buf = hal_irda_present() ? hal_irda_buffer() : NULL;
    if (!buf) {
        s_on = false;
        return;
    }
    if (!s_on) {
        irlink_init(&s_link, tx, NULL, buf, HAL_IRDA_BEAM_MAX, bt_name());
        s_on = true;
    }
    hal_irda_power(true);
    irlink_listen(&s_link, true);
}

void irbeam_stop(void)
{
    if (s_on) {
        irlink_stop(&s_link);
        hal_irda_power(false);
    }
}

/* The received beam was answered (stored or declined). */
static void answered(void)
{
    irlink_release(&s_link);
}

static void note(irlink_ev_t ev)
{
    if (ev == IRL_RECEIVED) {
        LOG_I(TAG, "a beam of %d bytes from '%s'", irlink_received(&s_link), irlink_from(&s_link));
        beam_offer(s_link.buf, irlink_received(&s_link), answered);
        return;
    }
    if (ev != IRL_NONE) {
        s_result = ev;
        if (ev != IRL_PEER) {
            irlink_listen(&s_link, true);
        }
    }
}

bool irbeam_handle(const evt_t *e)
{
    if (e->type != EVT_IRDA || !s_on) {
        return false;
    }
    uint8_t in[256];
    int n;
    bool sending = s_link.mode == IRLINK_SEND;
    s_link.refuse = beam_offer_open(); /* a Bluetooth or NFC beam is being offered */
    while ((n = hal_irda_read(in, sizeof(in))) > 0) {
        note(irlink_feed(&s_link, in, n, now_ms()));
    }
    return !sending;
}

uint8_t *irbeam_buffer(void)
{
    return s_on && !irlink_received(&s_link) ? s_link.buf : NULL;
}

bool irbeam_send(int len)
{
    if (!s_on || irlink_received(&s_link) || len <= 0 || len > HAL_IRDA_BEAM_MAX) {
        return false;
    }
    irlink_set_name(&s_link, bt_name());
    s_result = IRL_NONE;
    irlink_send(&s_link, len, now_ms());
    irbeam_tick(); /* the first probe now */
    return true;
}

int irbeam_due_ms(void)
{
    return s_on && s_link.mode == IRLINK_SEND ? irlink_due_ms(&s_link, now_ms()) : -1;
}

void irbeam_tick(void)
{
    if (s_on) {
        note(irlink_tick(&s_link, now_ms()));
    }
}

irlink_ev_t irbeam_result(void)
{
    irlink_ev_t r = s_result;
    s_result = IRL_NONE;
    return r;
}

const char *irbeam_peer(void)
{
    return irlink_peer(&s_link);
}

bool irbeam_sending(void)
{
    return s_on && s_link.mode == IRLINK_SEND && (s_link.started || s_link.waiting);
}

void irbeam_cancel(void)
{
    if (s_on && s_link.mode == IRLINK_SEND) {
        irlink_stop(&s_link);
        irlink_listen(&s_link, true);
    }
    s_result = IRL_NONE;
}
