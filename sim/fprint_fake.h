/* fprint_fake.h — the simulated fingerprint reader (fprint_fake.c, docs/fingerprint.md). */
#ifndef PDA_SIM_FPRINT_FAKE_H
#define PDA_SIM_FPRINT_FAKE_H

#include <stdbool.h>
#include <stdint.h>

void sim_fprint_plugged(bool on);
void sim_fprint_power(bool on);
bool sim_fprint_on(void);
void sim_fprint_from_pda(const uint8_t *data, int len);
int32_t sim_fprint_due_ms(void);
void sim_fprint_tick(void);
/* Script commands `fprint ...`; false with *why on a failed check or a mistake. */
bool sim_fprint_command(int argc, char **argv, const char **why);

#endif
