/* maker_fake.h — the simulated Maker module's chips (maker_fake.c, docs/maker.md). */
#ifndef PDA_SIM_MAKER_FAKE_H
#define PDA_SIM_MAKER_FAKE_H

#include <stdbool.h>
#include <stdint.h>

#define SIM_MAKER_ADS1115 0x49
#define SIM_MAKER_TCA9534 0x20

/* The module is (not) plugged in. */
void sim_maker_plugged(bool on);
/* EXP_3V3 on or off: the chips start from their power-on state. */
void sim_maker_power(bool on);
/* The module-specific bytes of its ID EEPROM (docs/maker.md); returns how many. */
int sim_maker_id_data(uint8_t *out, int cap);
/* The voltage at input terminal ch (0..3), before the module's divider. */
void sim_maker_volts(int ch, double v);
/* Something outside drives header pin n (0..7): 0, 1, or -1 nothing (the pull-up). An
 * input that changes pulls EXP_INT, as the TCA9534's INT does. */
void sim_maker_pin(int n, int level);
/* What header pin n shows: 0 or 1; *out is true when the PDA drives it as an output. */
int sim_maker_pin_level(int n, bool *out);
/* An I2C transaction from hal_exp_i2c(); -1 when no chip answers at addr. */
int sim_maker_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx);

#endif
