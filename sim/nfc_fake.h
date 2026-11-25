/*
 * nfc_fake.h — the simulated NFC field (hal_nfc_* for the simulator and the unit tests):
 * a tag held to the device (answered by os/nfc_emu, the code the device emulates with),
 * or a phone reading the device while it acts as a tag (os/nfc_read against the
 * device's own responder).
 */
#ifndef PDA_SIM_NFC_FAKE_H
#define PDA_SIM_NFC_FAKE_H

#include <stdbool.h>
#include <stdint.h>

#include "os/nfc_tag.h"

/* Builds a test tag: model "ntag213" / "ntag215" / "ntag216" (Type 2), "t4" (Type 4),
 * "payment" (a bank card: says what it is, nothing more), "classic1k", "felica". `msg`
 * is the NDEF message to put on it (NULL: blank, formatted). False for an unknown model. */
bool nfc_fake_make(nfc_tag_t *t, const char *model, const uint8_t *msg, uint32_t len);
/* Holds a tag to the device (copied), or takes it away. */
void nfc_fake_put(const nfc_tag_t *t);
void nfc_fake_away(void);
/* The tag being held (as the device may have written it), or NULL. */
const nfc_tag_t *nfc_fake_tag(void);
/* A phone reads the device while it acts as a tag: 1 and *out, or NFC_E_* (nothing
 * listening: NFC_E_NONE). Posts the field and selection events around it. */
int nfc_fake_phone_read(nfc_tag_t *out);
/* A phone writes an NDEF message onto the device while it acts as a tag: 1 or NFC_E_*. */
int nfc_fake_phone_write(const uint8_t *msg, uint32_t len);
/* The simulated board turned off (or on): while off, a tag held to it wakes it if the
 * device asked for that (hal_nfc_set_wake). */
void nfc_fake_set_off(bool off);
/* Whether the device asked to wake on a tap (hal_nfc_set_wake). */
bool nfc_fake_wake_armed(void);

#endif
