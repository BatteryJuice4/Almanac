/* port_xpin.h — the numbers of pins on an I2C output expander (hal/port.h, "Pins on an I2C
 * output expander"). Its own header so a device's pins.h can use PORT_XPIN without port.h. */
#ifndef PDA_PORT_XPIN_H
#define PDA_PORT_XPIN_H

#define PORT_XPIN_BASE 100
#define PORT_XPIN(n)   (PORT_XPIN_BASE + (n))

#endif /* PDA_PORT_XPIN_H */
