/* radio_fake.h — the simulated radio receiver, an Si4735 (radio_fake.c). */
#ifndef PDA_SIM_RADIO_FAKE_H
#define PDA_SIM_RADIO_FAKE_H

#include <stdbool.h>
#include <stdint.h>

#define SIM_RADIO_ADDR 0x11 /* SEN low */

/* The receiver is there (powered by its module or part) or not. */
void sim_radio_plugged(bool on);
/* An I2C transaction for it; -1 if it is not there or not this address. */
int sim_radio_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx);
/* The stations on the air: clear them, or add one. band: 'f' FM, else AM/SW/LW (kHz).
 * rssi in dBuV; name: RDS station name ("" none), text: RDS radio text. */
void sim_radio_clear(void);
void sim_radio_add(char band, uint32_t khz, int rssi, const char *name, const char *text, int pty);
/* What it is doing, for scripts' asserts: "off", "fm 101100", "am 810". */
void sim_radio_describe(char *out, int cap);
/* The volume and mute the OS last set (0..63, -1 never). */
int sim_radio_volume(void);
bool sim_radio_muted(void);

#endif
