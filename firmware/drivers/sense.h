/*
 * sense.h — the analog voltages that are only powered while they are read (the battery's
 * divider, the brightness wheel): pins.h's PIN_SENSE_EN switches them on.
 */
#ifndef PDA_SENSE_H
#define PDA_SENSE_H

/* From the start() of each part that uses it, before its task runs: the switch off, the lock
 * made. */
void sense_start(void);
/* `pin` in mV, read `settle_ms` after switching the supply on; -1: not an analog pin.
 * Blocks; one reader at a time. */
int sense_mv(int pin, int settle_ms);

#endif
