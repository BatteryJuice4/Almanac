/*
 * beam.h — sending a record to another Almanac over Bluetooth or NFC (os/nfcbeam.h),
 * and receiving one.
 *
 * Wire format (docs/beam.md): a short text header, a blank line, then the record in the
 * same open format the app stores (a memo's Markdown, ...). Each kind of record is
 * received by the app that registered it: on "Accept", the running app is stopped (so it
 * saves), the app's store function saves the record, and that app opens.
 */
#ifndef PDA_OS_BEAM_H
#define PDA_OS_BEAM_H

#include <stdbool.h>

#include "os/evt.h"
#include "os/os.h"

/* BEAM_APP (2026-12-09): a card app's package (os/beam_app.h). */
typedef enum { BEAM_MEMO, BEAM_CONTACT, BEAM_EVENT, BEAM_TODO, BEAM_APP, BEAM_KINDS } beam_kind_t;

#define BEAM_TITLE_MAX 40

/*
 * Saves a received record (body is not NUL-terminated). Runs between apps, with the app
 * heap free for its use. False if it could not be saved; it shows its own alert.
 */
typedef bool (*beam_store_fn)(const char *body, int len);

void beam_register(beam_kind_t kind, const os_app_t *app, beam_store_fn store);

/* The title store functions give their alerts: "Beam", or what another caller sets
 * (os/qr_act.c: "Scan"); NULL sets "Beam" again. */
const char *beam_alert_title(void);
void beam_set_alert_title(const char *title);

/*
 * Beam UI: looks for Almanacs over Bluetooth (turning it on if the user agrees) and lets
 * the user pick one, and meanwhile, on a device with NFC, sends to an Almanac held back
 * to back (small beams over NFC, bigger ones over Bluetooth to that Almanac). Modal;
 * `body` must stay valid until it returns. True if it was sent.
 */
bool beam_send(beam_kind_t kind, const char *title, const char *body, int len);

/* Writes a record's body into out (cap bytes). Returns its length, or -1 if it does not
 * fit. Called once to check the size and again for each attempt to send. */
typedef int (*beam_fill_fn)(char *out, int cap, void *ctx);

/* Like beam_send(), for records written straight into the beam buffer. */
bool beam_send_fill(beam_kind_t kind, const char *title, beam_fill_fn fill, void *ctx);
/* The same with an app's "id:" and "version:" header lines (BEAM_APP). */
bool beam_send_app(const char *id, const char *title, const char *version, beam_fill_fn fill,
                   void *ctx);

/* Builds a beam into buf (exposed for tests). Returns its length, or -1 if too big. */
int beam_build(uint8_t *buf, int cap, beam_kind_t kind, const char *title, const char *from,
               const char *body, int len);
/* The same for an app (its id and version in the header). */
int beam_build_app(uint8_t *buf, int cap, const char *id, const char *title, const char *version,
                   const char *from, const char *body, int len);

typedef struct {
    beam_kind_t kind;
    char title[BEAM_TITLE_MAX + 1];
    char from[BEAM_TITLE_MAX + 1];
    char id[BEAM_TITLE_MAX + 1];      /* BEAM_APP: the package's id */
    char version[BEAM_TITLE_MAX + 1]; /* BEAM_APP: its version, or "" */
    const char *body;
    int len;
} beam_info_t;

/* The beam being stored (inside a beam_store_fn), for its header. */
const beam_info_t *beam_incoming(void);

/* Parses a received beam. False if it is not one we understand. */
bool beam_parse(const uint8_t *data, int len, beam_info_t *out);

/* The OS passes EVT_BT here; true if it was used (a beam arrived and was answered). */
bool beam_handle(const evt_t *e);

/* A beam that arrived (over Bluetooth or NFC): asks the user and, on Yes, has its app
 * store it. `data` must stay valid until `done` is called (once, when it was stored,
 * declined or dropped). */
void beam_offer(const uint8_t *data, int len, void (*done)(void));
/* True from beam_offer() until its `done`: while one beam is being offered (or stored),
 * another that arrives is turned away (dropped and its `done` called at once), and the
 * transports that can tell new senders "busy" do (os/irbeam.c). */
bool beam_offer_open(void);

#endif /* PDA_OS_BEAM_H */
