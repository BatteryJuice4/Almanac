/*
 * pda_radio.c — pda.h revision 69: card apps work the radio (os/radio.h). What the radio does
 * is news (PDA_EVT_RADIO) for the running app once it has used a pda_radio_* call: a radio app
 * hears the changes even when the built-in Radio app or another app tuned it.
 */
#include "os/pda_radio.h"

#include <stdio.h>
#include <string.h>

#include "os/evt.h"
#include "os/pda_rt.h"
#include "os/radio.h"
#include "pda.h"

static bool s_used;     /* the running card app has used the radio */
static unsigned s_news; /* PDA_RADIO_EV_* bits not yet delivered */

static void listener(unsigned changed)
{
    if (!s_used || !pda_rt_id()[0]) {
        return;
    }
    s_news |= changed;
}

static void used(void)
{
    s_used = true;
}

void pda_radio_init(void)
{
    radio_listen(listener);
}

bool pda_radio_news(pda_event_t *out)
{
    if (!s_news) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->type = PDA_EVT_RADIO;
    out->key = (int)s_news; /* the bits gather while the app is busy: one event */
    s_news = 0;
    return true;
}

void pda_radio_remind(void)
{
    if (s_news) {
        evt_post_ctl(EVT_RADIO, 0, 0);
    }
}

void pda_radio_app_stopped(void)
{
    s_used = false; /* the radio goes on */
    s_news = 0;
}

int pda_radio_play(int band, uint32_t khz)
{
    used();
    if (band < PDA_RADIO_FM || band > PDA_RADIO_LW) {
        return PDA_E_INVAL;
    }
    if (!radio_there()) {
        return PDA_E_NOENT;
    }
    return radio_play(band, khz, pda_rt_id()) ? PDA_OK : PDA_E_INVAL;
}

int pda_radio_tune(uint32_t khz)
{
    used();
    if (!radio_there()) {
        return PDA_E_NOENT;
    }
    return radio_tune(khz) ? PDA_OK : PDA_E_INVAL;
}

int pda_radio_seek(int direction)
{
    used();
    if (!radio_there()) {
        return PDA_E_NOENT;
    }
    return radio_seek(direction >= 0 ? 1 : -1) ? PDA_OK : PDA_E_NOENT;
}

int pda_radio_step(int direction)
{
    used();
    if (!radio_there()) {
        return PDA_E_NOENT;
    }
    return radio_step(direction >= 0 ? 1 : -1) ? PDA_OK : PDA_E_NOENT;
}

void pda_radio_stop(void)
{
    used();
    radio_stop();
}

int pda_radio_status(pda_radio_status_t *out)
{
    used();
    if (!out) {
        return PDA_E_INVAL;
    }
    radio_status_t st;
    radio_status(&st);
    memset(out, 0, sizeof(*out));
    out->state = st.state;
    out->band = st.band;
    out->khz = st.khz;
    out->rssi = st.rssi;
    out->snr = st.snr;
    out->valid = st.valid;
    out->stereo = st.stereo;
    out->muted = radio_muted();
    out->sleep_s = radio_sleep_left_s();
    out->pty = st.pty;
    out->pi = st.pi;
    snprintf(out->name, sizeof(out->name), "%s", st.name);
    snprintf(out->text, sizeof(out->text), "%s", st.text);
    snprintf(out->owner, sizeof(out->owner), "%s", radio_owner());
    return PDA_OK;
}

int pda_radio_band(int band, uint32_t *lo, uint32_t *hi, uint32_t *step)
{
    used();
    uint32_t a, b, c;
    if (!radio_band(band, &a, &b, &c)) {
        return PDA_E_INVAL;
    }
    if (lo) {
        *lo = a;
    }
    if (hi) {
        *hi = b;
    }
    if (step) {
        *step = c;
    }
    return PDA_OK;
}

int pda_radio_preset_count(void)
{
    used();
    return radio_preset_count();
}

int pda_radio_preset(int index, pda_radio_preset_t *out)
{
    used();
    radio_preset_t p;
    if (!out || !radio_preset_get(index, &p)) {
        return out ? PDA_E_NOENT : PDA_E_INVAL;
    }
    memset(out, 0, sizeof(*out));
    out->band = p.band;
    out->khz = p.khz;
    snprintf(out->name, sizeof(out->name), "%s", p.name);
    return PDA_OK;
}

int pda_radio_preset_add(int band, uint32_t khz, const char *name)
{
    used();
    uint32_t lo, hi;
    if (!radio_band(band, &lo, &hi, NULL) || khz < lo || khz > hi) {
        return PDA_E_INVAL;
    }
    if (radio_preset_find(band, khz) < 0 && radio_preset_count() >= RADIO_PRESETS_MAX) {
        return PDA_E_NOMEM;
    }
    int i = radio_preset_add(band, khz, name ? name : "");
    return i >= 0 ? i : PDA_E_IO;
}
