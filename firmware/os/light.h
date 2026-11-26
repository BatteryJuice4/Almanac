/*
 * light.h — the front light follows the brightness wheel (CLAUDE.md §2).
 *
 * The level is saved in settings ("light.level") so the light comes back at once, at the
 * same brightness, after turning off and on, before the wheel's first reading.
 */
#ifndef PDA_OS_LIGHT_H
#define PDA_OS_LIGHT_H

#include <stdbool.h>

#include "os/evt.h"

/* At start-up (after cfg_load): the light on at the wheel's level, or the saved one. */
void light_init(void);
/* EVT_WHEEL: the light follows. Returns false (apps may show the level). */
bool light_handle(const evt_t *e);
/* Turning off: the light off (the saved level stays). */
void light_off(void);
/* The current level, 0..100. */
int light_level(void);

#endif /* PDA_OS_LIGHT_H */
