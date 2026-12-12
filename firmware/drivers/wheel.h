/*
 * wheel.h — turns readings of a thumbwheel potentiometer into a steady 0..100 level.
 * Header only, no hardware access: the board reads the wheel (drivers/wheel_adc.c), the
 * host unit test checks the filter.
 *
 * The wiper is read as a fraction of the wheel's supply, in tenths of a percent. The
 * last WHEEL_END_PERMILLE at each end is a dead band, so the stops reliably give 0 and
 * 100 despite the track's end resistance and ADC noise. A new position only counts once
 * it is more than WHEEL_HYST_PERMILLE from the last one, so a wheel resting between two
 * levels does not flicker (and, the dead band being the wider, the stops still give
 * 0 and 100).
 */
#ifndef PDA_DRIVERS_WHEEL_H
#define PDA_DRIVERS_WHEEL_H

#define WHEEL_END_PERMILLE  30
#define WHEEL_HYST_PERMILLE 12
/* So the stops always give 0 and 100: a resting position within the hysteresis of a
 * stop is still inside its dead band. */
_Static_assert(WHEEL_END_PERMILLE > WHEEL_HYST_PERMILLE, "dead band narrower than hysteresis");

typedef struct {
    int pos; /* permille of travel; -1 before the first reading */
} wheel_t;

static inline void wheel_reset(wheel_t *w)
{
    w->pos = -1;
}

/* A reading of `mv` from a wheel fed with `vref_mv`; returns the level, 0..100. */
static inline int wheel_update(wheel_t *w, int mv, int vref_mv)
{
    int p = vref_mv > 0 ? (int)((long)mv * 1000 / vref_mv) : 0;
    p = p < 0 ? 0 : p > 1000 ? 1000 : p;
    if (w->pos < 0 || p - w->pos > WHEEL_HYST_PERMILLE || w->pos - p > WHEEL_HYST_PERMILLE) {
        w->pos = p;
    }
    int span = 1000 - 2 * WHEEL_END_PERMILLE;
    int l = ((w->pos - WHEEL_END_PERMILLE) * 100 + span / 2) / span;
    return l < 0 ? 0 : l > 100 ? 100 : l;
}

#endif /* PDA_DRIVERS_WHEEL_H */
