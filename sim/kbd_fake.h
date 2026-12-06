/* kbd_fake.h — the simulated keyboard sled (kbd_fake.c, docs/keyboard.md). */
#ifndef PDA_SIM_KBD_FAKE_H
#define PDA_SIM_KBD_FAKE_H

#include <stdbool.h>
#include <stdint.h>

void sim_kbd_plugged(bool on);
bool sim_kbd_on(void);
/* EXP_3V3 on or off: the sled's MCU starts afresh / stops. */
void sim_kbd_power(bool on);
/* Bytes the PDA wrote to the module UART. */
void sim_kbd_from_pda(const uint8_t *data, int len);
/* Milliseconds of simulated time until its next key step or resent report (-1: none);
 * sim_kbd_tick() does what is due. */
int32_t sim_kbd_due_ms(void);
void sim_kbd_tick(void);
/* Script commands: kbd type WORDS... | press KEY[+KEY...] | release | led caps|off |
 * drop N | garbage. False and a message if the command is wrong. */
bool sim_kbd_command(int argc, char **argv, const char **why);

#endif
