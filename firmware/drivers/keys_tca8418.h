/*
 * keys_tca8418.h — the TCA8418's pins that are not buttons, for the device's other parts.
 * Pin numbers are the chip's: ROW0-7 are 0-7, COL0-9 are 8-17. pins.h lists what they are for:
 *   #define TCA_SPARE_PINS {17, TCA_OUT_LOW}, {15, TCA_STATUS_PULLUP}
 */
#ifndef PDA_KEYS_TCA8418_H
#define PDA_KEYS_TCA8418_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    TCA_OUT_LOW,       /* an output, low at the start */
    TCA_IN,            /* an input, no pull-up */
    TCA_STATUS,        /* an input whose changes are told (keys_tca8418_on_status) */
    TCA_STATUS_PULLUP, /* the same for an open-drain line */
} keys_tca8418_use_t;

/* All false while there is no TCA8418. */
bool keys_tca8418_out(int pin, bool high);
bool keys_tca8418_inputs(uint32_t *levels); /* all 18 pins, bit n = pin n */
/* Whether a status pin's changes are told (a line that toggles for no good reason). */
bool keys_tca8418_status_events(int pin, bool on);
/* fn is called from the buttons' task when a status pin changed; up to KEYS_TCA8418_LISTENERS
 * parts may ask (each then reads the levels it cares about). */
#define KEYS_TCA8418_LISTENERS 4
void keys_tca8418_on_status(void (*fn)(void));

#endif
