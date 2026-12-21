/*
 * xpin.h — pins on an I2C output expander (hal/port.h: PORT_XPIN). Each port's port_pin,
 * port_pin_set and port_pin_get hand a pin number from PORT_XPIN_BASE up to these. Chip
 * independent: they talk to the expander with port_i2c.
 */
#ifndef PDA_XPIN_H
#define PDA_XPIN_H

#include <stdbool.h>

#include "port.h"

void xpin_mode(int n, port_pin_mode_t mode);
void xpin_set(int n, bool high);
bool xpin_get(int n);   /* the level last asked for (an output), or read (an input) */
bool xpin_there(void);  /* the expander answered */

#endif /* PDA_XPIN_H */
