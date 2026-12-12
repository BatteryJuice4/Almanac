/* clock_rv3032.h — the RV-3032-C7's 1 Hz output, for a display that needs it as its COM
 * inversion clock (LCD_EXTCOMIN in pins.h). */
#ifndef PDA_CLOCK_RV3032_H
#define PDA_CLOCK_RV3032_H

#include <stdbool.h>

/* False without the chip, or if it could not be set to 1 Hz. */
bool clock_rv3032_clkout(bool on);

#endif
