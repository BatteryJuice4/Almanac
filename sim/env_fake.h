/* env_fake.h — the simulated Environment Sensor module (env_fake.c). */
#ifndef PDA_SIM_ENV_FAKE_H
#define PDA_SIM_ENV_FAKE_H

#include <stdbool.h>
#include <stdint.h>

#define SIM_ENV_SHT4X  0x44
#define SIM_ENV_BME280 0x76
#define SIM_ENV_SCD4X  0x62

/* The module is (not) plugged in; with or without its CO2 sensor. */
void sim_env_plugged(bool on, bool with_co2);
/* "temp" (°C), "humidity" (%), "pressure" (hPa), "co2" (ppm). */
void sim_env_set(const char *what, double v);
/* An I2C transaction from hal_exp_i2c(). */
int sim_env_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx);

#endif
