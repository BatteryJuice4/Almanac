/* thermal_fake.h — the simulated thermal camera module (thermal_fake.c, docs/thermal.md). */
#ifndef PDA_SIM_THERMAL_FAKE_H
#define PDA_SIM_THERMAL_FAKE_H

#include <stdbool.h>
#include <stdint.h>

void sim_thermal_plugged(bool on);
bool sim_thermal_on(void);                               /* it is the module plugged in */
void sim_thermal_from_pda(const uint8_t *data, int len); /* its UART */
void sim_thermal_power_off(void);
int32_t sim_thermal_due_ms(void);
void sim_thermal_tick(void);
/* Script commands `thermal ...`; false with *why on a mistake. */
bool sim_thermal_command(int argc, char **argv, const char **why);

#endif
