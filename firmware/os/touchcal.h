/*
 * touchcal.h — the touch-screen calibration: three targets, kept in settings.
 *
 * The Digitizer screen shows the targets (touchcal_target), collects one raw reading per
 * target and calls touchcal_save. The OS calls touchcal_load at start-up so the HAL maps
 * pen positions before the first app runs. Stored as "touch.cal": the six raw values
 * "x0 y0 x1 y1 x2 y2" (the targets follow from the panel size).
 */
#ifndef PDA_OS_TOUCHCAL_H
#define PDA_OS_TOUCHCAL_H

#include <stdbool.h>
#include <stdint.h>

#define TOUCHCAL_POINTS 3

/* Where target i (0..2) sits on the panel, in pixels (whole panel, silkscreen included). */
void touchcal_target(int i, int *x, int *y);
/* Gives the stored calibration to the HAL. False if there is none or it is unusable. */
bool touchcal_load(void);
/* True if the panel needs a calibration and none is stored (first start). */
bool touchcal_needed(void);
/* Checks the readings (raw = {x0, y0, x1, y1, x2, y2}), gives them to the HAL and stores
 * them. False if they are implausible (taps not on three separate targets). */
bool touchcal_save(const int32_t raw[6]);

#endif /* PDA_OS_TOUCHCAL_H */
