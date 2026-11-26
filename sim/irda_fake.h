/*
 * irda_fake.h — the simulated infrared path (hal_irda_* for the simulator and the unit
 * tests): another Almanac, "Sam's PDA", that this device can be pointed at. It runs the
 * same link code (os/irlink.c) as the device.
 */
#ifndef PDA_SIM_IRDA_FAKE_H
#define PDA_SIM_IRDA_FAKE_H

#include <stdbool.h>
#include <stdint.h>

/* Sam's PDA comes into view, listening (busy: holding a beam it has not answered), or
 * goes out of view. Coming into view again forgets the beam it got last. */
void irda_fake_peer(bool busy);
void irda_fake_away(void);
/* The beam Sam's PDA received from this device (its bytes), or NULL. */
const uint8_t *irda_fake_received(int *len);
/* Sam's PDA (in view) sends these beam bytes to this device. False if not in view. */
bool irda_fake_send(const uint8_t *beam, int len);
/* How Sam's PDA's last send ended: IRL_SENT, IRL_BUSY, ... or IRL_NONE (still going). */
int irda_fake_result(void);
/* Whether the device's transceiver is on. */
bool irda_fake_powered(void);

#endif
