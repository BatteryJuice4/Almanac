/*
 * mesh.h — the Meshtastic module, on the PDA side (docs/meshtastic.md).
 *
 * Runs whenever the module is ready, whatever app is open: it answers the module, keeps
 * its node list, saves received texts to the card (MESH_LOG, then answers GOT) and shows
 * an alert for a new text unless the Mesh app is open. The Mesh app (apps/mesh) reads the
 * log and sends with mesh_send(). Apps get EVT_EXP with these ids:
 */
#ifndef PDA_OS_MESH_H
#define PDA_OS_MESH_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/mesh_proto.h"
#include "os/os.h"

enum { MESH_EV_TEXT = 110, MESH_EV_NODES, MESH_EV_STATUS, MESH_EV_SENT };

#define MESH_DIR   "/sd/PDA/mesh"
#define MESH_LOG   MESH_DIR "/messages.jsonl"
#define MESH_NODES 24

void mesh_set_app(const os_app_t *app); /* the Mesh app (no alerts while it is open) */

/* The OS passes EVT_EXP here (after exp_handle); true if it was used up. */
bool mesh_handle(const evt_t *e);

bool mesh_module_in(void);          /* the Meshtastic module is plugged in and ready */
const mesh_info_t *mesh_info(void); /* NULL until it said who it is */
int mesh_node_count(void);
const mesh_node_t *mesh_node(int i); /* most recently heard first */
/* The best name for a node number: its long name, else its short name, else !hex. */
void mesh_name(uint32_t num, char *out, int cap);
void mesh_refresh(void); /* asks for INFO and the node list again */

/*
 * Sends a text (to MESH_BROADCAST or a node) on the primary channel. One at a time:
 * returns false if the module is not ready, one is still waiting for ACCEPTED, or the
 * text is empty. The text goes into the log once the module takes it (MESH_EV_SENT,
 * value = 1 taken, 0 refused); delivery news arrives later as a log record.
 */
bool mesh_send(uint32_t to, const char *text);
bool mesh_sending(void);

/* Ids as the log writes them: nodes "!8a3f12c0" (Meshtastic's style), everyone "^all";
 * packet ids are 8 hex digits. mesh_parse_id() reads either kind. */
void mesh_node_id(uint32_t num, char out[12]);
bool mesh_parse_id(const char *s, uint32_t *out);

int mesh_unread(void); /* texts received since the Mesh app was last open */
void mesh_clear_unread(void);

#endif
