/*
 * weather_fake.h — the simulator's forecast servers (weather_fake.c, docs/weather.md):
 * api.met.no, api.weather.gov, api.openweathermap.org and api.pirateweather.net answer
 * in-process, in each service's own format, with weather made up around the simulated
 * clock. On by default, so tests never reach the real services; `weather fake off` lets
 * a build with real networking (PDA_SIM_REAL_NET) through.
 */
#ifndef PDA_SIM_WEATHER_FAKE_H
#define PDA_SIM_WEATHER_FAKE_H

#include <stdbool.h>
#include <stdint.h>

#include "net_sim.h"

bool weather_fake_match(const char *host, uint16_t port);
int weather_fake_connect(int h, const char *host); /* HAL_NET_OK */
void weather_fake_recv(int h, const void *data, int len);
void weather_fake_disconnect(int h);
void weather_fake_reset(void);
/* Script commands `weather ...` (sim/README.md); false with *why on a failed check. */
bool weather_fake_command(int argc, char **argv, const char **why);

#endif
