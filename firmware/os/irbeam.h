/*
 * irbeam.h — beaming over infrared (IrDA; docs/beam.md, "Infrared"). The top of one
 * Almanac pointed at another's, up to about a metre apart.
 *
 * Receiving: while the device is on, the transceiver listens; a beam that arrives is
 * offered like one from Bluetooth (beam_offer), and later senders are told "busy" until
 * it is answered. Sending (Beam's dialog, beam.c): irbeam_buffer(), fill it,
 * irbeam_send(); the link looks for an Almanac in front of it and sends when one answers.
 * The bytes are a beam as over Bluetooth (beam.h); os/irlink.h carries them.
 */
#ifndef PDA_OS_IRBEAM_H
#define PDA_OS_IRBEAM_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/irlink.h"

/* The transceiver on and listening (at start-up; after waking). No-op without IrDA. */
void irbeam_start(void);
/* The transceiver off (before turning off). */
void irbeam_stop(void);
bool irbeam_present(void);
/* The OS passes EVT_IRDA here. True if used (always, unless Beam's dialog is sending:
 * then it is left for the dialog, which calls irbeam_result()). */
bool irbeam_handle(const evt_t *e);

/* Sending. The beam buffer (HAL_IRDA_BEAM_MAX bytes), or NULL while a received beam is
 * waiting to be answered. */
uint8_t *irbeam_buffer(void);
/* Starts sending the len bytes in the buffer: looks for an Almanac until one answers. */
bool irbeam_send(int len);
/* Ms until irbeam_tick() is due, or -1 when not sending. */
int irbeam_due_ms(void);
void irbeam_tick(void);
/* The sender's news since the last call (IRL_PEER, IRL_SENT, IRL_BUSY, IRL_TOO_BIG,
 * IRL_FAILED), or IRL_NONE. After any but IRL_PEER it is finished and listening again. */
irlink_ev_t irbeam_result(void);
const char *irbeam_peer(void); /* the Almanac that answered */
bool irbeam_sending(void);     /* an Almanac answered and the beam is on its way */
/* Stops sending; listens again. */
void irbeam_cancel(void);

#endif
