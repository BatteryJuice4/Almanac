/* gps_fake.h — the simulated GPS module (gps_fake.c, docs/gps.md). */
#ifndef PDA_SIM_GPS_FAKE_H
#define PDA_SIM_GPS_FAKE_H

#include <stdbool.h>
#include <stdint.h>

void sim_gps_plugged(bool on);
/* Milliseconds of simulated time until its next second's sentences (-1: silent: not
 * plugged, powered off, or its UART closed); sim_gps_tick() sends them when due. */
int32_t sim_gps_due_ms(void);
void sim_gps_tick(void);
/* Script commands: gps at LAT LON [ALT] | move SPEED_MPS HEADING | fix none|2d|3d |
 * sats N | clock ISO | garbage. False and a message if the command is wrong. */
bool sim_gps_command(int argc, char **argv, const char **why);

#endif
