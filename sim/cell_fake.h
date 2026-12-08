/* cell_fake.h — the simulated cellular modem (cell_fake.c, docs/cellular.md). */
#ifndef PDA_SIM_CELL_FAKE_H
#define PDA_SIM_CELL_FAKE_H

#include <stdbool.h>
#include <stdint.h>

void sim_cell_plugged(bool on);
void sim_cell_power(bool on);
bool sim_cell_on(void);
void sim_cell_from_pda(const uint8_t *data, int len);
int32_t sim_cell_due_ms(void);
void sim_cell_tick(void);
/* Script commands `cell ...`; false with *why on a failed check or a mistake. */
bool sim_cell_command(int argc, char **argv, const char **why);

#endif
