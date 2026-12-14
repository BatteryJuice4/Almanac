#include "os/air.h"
#include "os/nfcbeam.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os/beam.h"
#include "os/bt.h"
#include "os/ndef.h"
#include "os/nfc_emu.h"
#include "os/nfc_read.h"

#define TAG "nfcbeam"

#define INBOX_MAGIC "almanac-inbox 1\n"
#define INBOX_SIZE  (NFCBEAM_DIRECT_MAX + 64) /* the inbox's NDEF file: a beam + record */

typedef struct {
    nfc_tag_t tag; /* the inbox; scratch while sending */
    nfc_emu_t emu;
    uint8_t msg[INBOX_SIZE];
} area_t;

_Static_assert(sizeof(area_t) <= HAL_NFC_AREA_BYTES, "NFC area");

static area_t *s;
static bool s_listening;
static bool s_holding; /* a received beam waits for its answer in s->tag */
static int s_paused;
static bool s_on_pad; /* on a wireless charging pad: its field upsets NFC (docs/decisions.md) */

static area_t *area(void)
{
    if (!s) {
        size_t size;
        void *p = hal_nfc_area(&size);
        s = size >= sizeof(area_t) ? p : NULL;
    }
    return s;
}

/* ---- The inbox record ------------------------------------------------------------------ */

int nfcbeam_inbox_text(const nfcbeam_inbox_t *in, char *out, int cap)
{
    int n = snprintf(out, (size_t)cap, INBOX_MAGIC "name: %s\nmax: %lu\n", in->name, (unsigned long)in->max);
    if (in->has_bt && n > 0 && n < cap) {
        const uint8_t *a = in->addr;
        n += snprintf(out + n, (size_t)(cap - n), "bt: %02X:%02X:%02X:%02X:%02X:%02X %u\n", a[0], a[1], a[2],
                      a[3], a[4], a[5], in->addr_type);
    }
    return n < cap ? n : -1;
}

bool nfcbeam_inbox_parse(const nfc_tag_t *t, nfcbeam_inbox_t *out)
{
    const uint8_t *m;
    uint32_t n;
    ndef_iter_t it;
    ndef_rec_t r;
    if (!nfc_tag_ndef(t, &m, &n)) {
        return false;
    }
    ndef_iter_init(&it, m, n);
    while (ndef_next(&it, &r)) {
        if (!ndef_is(&r, NDEF_TNF_MIME, NFCBEAM_INBOX_MIME) || r.len < sizeof(INBOX_MAGIC) - 1 ||
            memcmp(r.payload, INBOX_MAGIC, sizeof(INBOX_MAGIC) - 1)) {
            continue;
        }
        memset(out, 0, sizeof(*out));
        char text[160];
        uint32_t k = r.len < sizeof(text) - 1 ? r.len : sizeof(text) - 1;
        memcpy(text, r.payload, k);
        text[k] = '\0';
        for (char *line = text + sizeof(INBOX_MAGIC) - 1; *line;) {
            char *nl = strchr(line, '\n');
            if (nl) {
                *nl = '\0';
            }
            if (!strncmp(line, "name: ", 6)) {
                snprintf(out->name, sizeof(out->name), "%.*s", HAL_BT_NAME_MAX, line + 6);
            } else if (!strncmp(line, "max: ", 5)) {
                out->max = (uint32_t)strtoul(line + 5, NULL, 10);
            } else if (!strncmp(line, "bt: ", 4)) {
                unsigned a[6], ty;
                if (sscanf(line + 4, "%x:%x:%x:%x:%x:%x %u", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5], &ty) == 7) {
                    for (int i = 0; i < 6; i++) {
                        out->addr[i] = (uint8_t)a[i];
                    }
                    out->addr_type = (uint8_t)ty;
                    out->has_bt = true;
                }
            } /* other keys: a newer version; ignored */
            if (!nl) {
                break;
            }
            line = nl + 1;
        }
        return true;
    }
    return false;
}

void nfcbeam_inbox_tag(nfc_tag_t *t, const nfcbeam_inbox_t *in)
{
    char text[160];
    uint8_t msg[200];
    int n = nfcbeam_inbox_text(in, text, sizeof(text));
    ndef_writer_t w;
    ndef_w_init(&w, msg, sizeof(msg));
    ndef_w_mime(&w, NFCBEAM_INBOX_MIME, (const uint8_t *)text, n > 0 ? (uint32_t)n : 0);
    int len = ndef_w_finish(&w);
    nfc_emu_make_t4(t, msg, len > 0 ? (uint32_t)len : 0);
    t->size = INBOX_SIZE;
    snprintf(t->model, sizeof(t->model), "Almanac");
}

const uint8_t *nfcbeam_received(const nfc_tag_t *t, int *len)
{
    const uint8_t *m;
    uint32_t n;
    ndef_iter_t it;
    ndef_rec_t r;
    if (!nfc_tag_ndef(t, &m, &n)) {
        return NULL;
    }
    ndef_iter_init(&it, m, n);
    while (ndef_next(&it, &r)) {
        if (ndef_is(&r, NDEF_TNF_MIME, NFCBEAM_BEAM_MIME) && r.len > 0) {
            *len = (int)r.len;
            return r.payload;
        }
    }
    return NULL;
}

/* ---- Receiving ------------------------------------------------------------------------- */

static void listen(void)
{
    if (!area() || s_paused || s_holding || s_on_pad || air_on() || !hal_nfc_present()) {
        return;
    }
    nfcbeam_inbox_t in = {.max = NFCBEAM_DIRECT_MAX};
    snprintf(in.name, sizeof(in.name), "%s", bt_name());
    in.has_bt = hal_bt_address(in.addr, &in.addr_type);
    nfcbeam_inbox_tag(&s->tag, &in);
    nfc_emu_init(&s->emu, &s->tag, false);
    hal_nfc_target_t as;
    nfc_emu_target(&s->tag, &as);
    s_listening = hal_nfc_listen(&as, nfc_emu_respond, &s->emu);
}

static void stop(void)
{
    if (s_listening) {
        hal_nfc_off();
        s_listening = false;
    }
}

void nfcbeam_start(void)
{
    s_holding = false;
    s_on_pad = (hal_power_source() & HAL_PWR_WIRELESS) != 0;
    listen();
}

void nfcbeam_air_changed(void)
{
    if (air_on()) {
        stop();
    } else if (!s_listening) {
        listen();
    }
}

void nfcbeam_pause(void)
{
    if (s_paused++ == 0) {
        stop();
    }
}

void nfcbeam_resume(void)
{
    if (s_paused > 0 && --s_paused == 0) {
        listen();
    }
}

/* The received beam was answered (stored or declined): wait for the next one. */
static void beam_answered(void)
{
    s_holding = false;
    listen();
}

bool nfcbeam_handle(const evt_t *e)
{
    if (e->type == EVT_POWER) {
        bool pad = ((unsigned)e->ctl.value & HAL_PWR_WIRELESS) != 0;
        if (pad != s_on_pad) {
            s_on_pad = pad;
            if (pad) {
                stop(); /* no inbox while on the pad */
            } else if (!s_listening) {
                listen();
            }
        }
        return false;
    }
    if (e->type == EVT_BT) {
        if (e->ctl.id == HAL_BT_EV_STATE && s_listening && !s_holding &&
            (e->ctl.value == HAL_BT_OFF || e->ctl.value == HAL_BT_READY)) {
            stop(); /* the inbox gains or loses the Bluetooth address */
            listen();
        }
        return false;
    }
    if (e->type != EVT_NFC || !s_listening) {
        return false;
    }
    if (e->ctl.id == HAL_NFC_EV_FIELD && e->ctl.value == 0 && s->emu.written) {
        int len = 0;
        const uint8_t *data = nfcbeam_received(&s->tag, &len);
        stop(); /* keep what was written until it is answered */
        if (!data) {
            LOG_W(TAG, "something not a beam was written into the inbox; ignored");
            listen();
            return true;
        }
        LOG_I(TAG, "received %d bytes", len);
        s_holding = true;
        beam_offer(data, len, beam_answered);
    }
    return true;
}

/* ---- Sending --------------------------------------------------------------------------- */

int nfcbeam_send(const uint8_t *beam, int len, hal_bt_dev_t *peer)
{
    if (!area() || s_listening || s_holding) {
        return NFCB_FAILED;
    }
    nfc_tag_t *t = &s->tag;
    int rc = nfc_read(t);
    hal_nfc_off();
    if (rc == NFC_E_NONE) {
        return NFCB_NONE;
    }
    if (rc < 0) {
        return NFCB_LOST;
    }
    nfcbeam_inbox_t in;
    if (!nfcbeam_inbox_parse(t, &in)) {
        return NFCB_NOT_ALMANAC;
    }
    memset(peer, 0, sizeof(*peer));
    snprintf(peer->name, sizeof(peer->name), "%s", in.name[0] ? in.name : "the other Almanac");
    if (len <= NFCBEAM_DIRECT_MAX && (uint32_t)len <= in.max) {
        ndef_writer_t w;
        ndef_w_init(&w, s->msg, sizeof(s->msg));
        ndef_w_mime(&w, NFCBEAM_BEAM_MIME, beam, (uint32_t)len);
        int n = ndef_w_finish(&w);
        rc = n > 0 ? nfc_write_ndef(s->msg, (uint32_t)n) : NFC_E_FULL;
        hal_nfc_off();
        if (rc == 1) {
            LOG_I(TAG, "sent %d bytes to %s", len, peer->name);
            return NFCB_SENT;
        }
        return rc == NFC_E_NONE || rc == NFC_E_LOST || rc == HAL_NFC_E_TIMEOUT || rc == HAL_NFC_E_CRC
                   ? NFCB_LOST
                   : NFCB_FAILED;
    }
    if (!in.has_bt) {
        return NFCB_NO_BT;
    }
    memcpy(peer->addr, in.addr, 6);
    peer->addr_type = in.addr_type;
    peer->pda = true;
    return NFCB_HANDOVER;
}
