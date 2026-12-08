/*
 * envsense.h — the Environment Sensor module (docs/modules.md, module 3): temperature,
 * humidity, pressure and CO2 from the chips on the module, over the expansion I2C.
 *
 * Chips (any may be missing; env_open() finds which answer):
 *   Sensirion SHT4x at 0x44  temperature, humidity (preferred for both)
 *   Bosch BME280 at 0x76     pressure (and temperature, humidity if there is no SHT4x)
 *   Sensirion SCD41 at 0x62  CO2, in periodic mode while open (~15 mA), powered down after
 *
 * The drivers are third_party/{sht4x,bme280,scd4x}-driver. Nothing here blocks for more
 * than the ~10 ms of one SHT4x/BME280 measurement.
 */
#ifndef PDA_OS_ENVSENSE_H
#define PDA_OS_ENVSENSE_H

#include <stdbool.h>
#include <stdint.h>

/* Which values a reading (or the module) has. */
#define ENV_HAS_TEMP     0x01u
#define ENV_HAS_HUMIDITY 0x02u
#define ENV_HAS_PRESSURE 0x04u
#define ENV_HAS_CO2      0x08u

typedef struct {
    unsigned has;     /* ENV_HAS_* */
    int32_t temp_mc;  /* milli-degrees C */
    int32_t rh_mpct;  /* milli-percent */
    int32_t press_pa; /* pascals */
    int32_t co2_ppm;
} env_reading_t;

/* True while an Environment Sensor module is plugged in and identified. */
bool env_module_present(void);

/* Finds the chips and starts the CO2 sensor measuring. Returns what the module can measure
 * (ENV_HAS_*), 0 if nothing answered. */
unsigned env_open(void);
/* Finds the temperature, humidity and pressure chips only: the CO2 sensor stays powered
 * down (for a quick look, as Weather's indoor reading: it draws ~15 mA measuring). */
unsigned env_open_basic(void);
/* Stops and powers down the CO2 sensor (the others sleep by themselves). */
void env_close(void);

/* Measures temperature, humidity and pressure now, and adds the latest CO2 result if one
 * came since the last call (has & ENV_HAS_CO2 only then). False if nothing answered. */
bool env_read(env_reading_t *out);

/* How often the CO2 sensor has a new result (ms): a good interval for env_read(). */
#define ENV_PERIOD_MS 5000

#endif
