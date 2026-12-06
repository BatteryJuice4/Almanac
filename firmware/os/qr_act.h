/*
 * qr_act.h — what the Almanac does with a scanned code (docs/qr.md): a confirmation
 * that says what will happen, then the action: join a Wi-Fi network, add a contact,
 * event, to-do or expense, save a memo, or open the app an ALMANAC: code names.
 *
 * Built-in apps register the OPEN= names they take with a store function (the same kind
 * as their beam receivers, os/beam.h). The code is kept in the handoff area
 * (hal_handoff_area) while the target app opens, so it may come from an app's heap.
 */
#ifndef PDA_OS_QR_ACT_H
#define PDA_OS_QR_ACT_H

#include <stdbool.h>

#include "os/beam.h"
#include "os/qr.h"

/* A built-in target for OPEN=name codes ("memo", "address", "datebook", "todo",
 * "expense"); the standard kinds go to the same targets. */
void qr_act_register(const char *name, const os_app_t *app, beam_store_fn store);

/* Asks about a scanned code and, on yes, acts (an app may be opened after the running one
 * stops). Modal. A part of a multi-part ALMANAC: code is not acted on here: join the
 * parts first (qr_join_t) and call qr_act_offer_almanac(). True if something was done. */
bool qr_act_offer(const char *text, int n);
/* The same for an ALMANAC: code whose body was joined from parts (hdr from the first). */
bool qr_act_offer_almanac(const qr_alm_t *hdr, const char *body, int n);

/* The code an installed app was opened with (pda_qr_body / pda_qr_field, pda.h
 * revision 5): only while that app runs. -1 if none. */
int qr_act_app_body(char *out, int cap);
int qr_act_app_field(const char *key, char *out, int cap);
/* The OS calls this when an app stops: its code is forgotten. */
void qr_act_app_stopped(const os_app_t *app);

#endif
