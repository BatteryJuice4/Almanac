/*
 * aout_fake.h — the simulated sound outputs: the built-in codec and jack, Bluetooth headphones
 * (aout_fake.c).
 */
#ifndef PDA_SIM_AOUT_FAKE_H
#define PDA_SIM_AOUT_FAKE_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"

void sim_aout_fit(bool on);       /* the codec built in, from the next start */
bool sim_aout_fitted_next(void);
void sim_aout_boot(void);         /* a start */
void sim_aout_tick(void);
int32_t sim_aout_due_ms(void);
bool sim_aout_command(int argc, char **argv, const char **why); /* jack, btaudio, aout */

void sim_btaudio_update(void);    /* Bluetooth went on or off */
int sim_btaudio_scan(hal_bt_dev_t *out, int cap);
void sim_bt_scan_audio(void);     /* hal_sim.c */

#endif
