/*
 * nfcbeam.h — beaming over NFC (docs/beam.md, "NFC"). Holding two Almanacs back to back:
 *
 * Receiving: while the device is on and nothing else uses NFC, it acts as a writable
 * Type 4 tag, its "beam inbox". The inbox's NDEF message is one record of type
 * NFCBEAM_INBOX_MIME telling the sender this device's name, the largest beam it takes
 * over NFC and, while its Bluetooth is on, its Bluetooth address. A sender writes a beam
 * into it as one NFCBEAM_BEAM_MIME record (the bytes are a beam as over Bluetooth,
 * beam.h); when the sender's field goes, the beam is offered like one from Bluetooth.
 *
 * Sending (Beam's dialog, beam.c): looks for an inbox a few times a second. A beam of up
 * to NFCBEAM_DIRECT_MAX bytes is written straight into it; a bigger one goes over
 * Bluetooth to the address the inbox gave (a "handover": no scanning or picking).
 */
#ifndef PDA_OS_NFCBEAM_H
#define PDA_OS_NFCBEAM_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "os/evt.h"
#include "os/nfc_tag.h"

#define NFCBEAM_DIRECT_MAX 2048 /* largest beam sent straight over NFC, bytes */
#define NFCBEAM_INBOX_MIME "application/vnd.almanac.inbox"
#define NFCBEAM_BEAM_MIME  "application/vnd.almanac.beam"

typedef struct {
    char name[HAL_BT_NAME_MAX + 1];
    uint32_t max; /* largest beam it takes over NFC */
    bool has_bt;  /* its Bluetooth is on: bigger beams can come that way */
    uint8_t addr[6];
    uint8_t addr_type;
} nfcbeam_inbox_t;

/* The inbox record's text and back (exposed for the simulator's fake Almanac, tests). */
int nfcbeam_inbox_text(const nfcbeam_inbox_t *in, char *out, int cap);
bool nfcbeam_inbox_parse(const nfc_tag_t *t, nfcbeam_inbox_t *out);
/* Makes t a writable inbox tag for `in`. */
void nfcbeam_inbox_tag(nfc_tag_t *t, const nfcbeam_inbox_t *in);
/* The beam written into an inbox tag (its bytes, in t's memory), or NULL. */
const uint8_t *nfcbeam_received(const nfc_tag_t *t, int *len);

/* Starts listening for beams (at start-up; after waking). No-op without NFC. */
void nfcbeam_start(void);
/* Something else uses NFC (the NFC app, Beam's dialog): stop listening until the
 * matching resume. Nested calls count. */
/* Airplane mode turned on or off (os/air.h): no waiting for others while it is on. */
void nfcbeam_air_changed(void);
void nfcbeam_pause(void);
void nfcbeam_resume(void);
/* The OS passes EVT_NFC (true if used), EVT_BT and EVT_POWER (never used: the inbox
 * follows Bluetooth going on or off, and is closed while the device is on a wireless
 * charging pad, whose field upsets NFC). */
bool nfcbeam_handle(const evt_t *e);

enum {
    NFCB_SENT = 1,          /* written into the other Almanac's inbox */
    NFCB_NONE = 0,          /* nothing there */
    NFCB_LOST = -20,        /* something there, but it moved away part way */
    NFCB_NOT_ALMANAC = -21, /* a tag or phone, not an Almanac */
    NFCB_HANDOVER = -22,    /* too big for NFC: send over Bluetooth to *peer */
    NFCB_NO_BT = -23,       /* too big for NFC, and the other one's Bluetooth is off */
    NFCB_FAILED = -24,
};
/* One look for another Almanac while paused (Beam's dialog). peer->name is set whenever
 * an Almanac answered. */
int nfcbeam_send(const uint8_t *beam, int len, hal_bt_dev_t *peer);

#endif
