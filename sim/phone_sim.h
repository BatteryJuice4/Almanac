/* phone_sim.h — the simulated flip phone (phone_sim.c). */
#ifndef PDA_PHONE_SIM_H
#define PDA_PHONE_SIM_H

#include <stdbool.h>
#include <stdint.h>

#define PHONE_W 288 /* the picture of the whole phone */
#define PHONE_H 600

bool sim_phone(void);     /* the simulated device is the phone */
void sim_phone_use(void); /* --device phone: before the OS starts */
void sim_phone_lid(bool closed);
const uint32_t *sim_phone_lid_pixels(int *w, int *h);
/* The whole phone, 0xRRGGBB, with the keys held down dark. */
const uint32_t *sim_phone_body(void);
int sim_phone_key_at(int x, int y); /* KEY_NONE: none there */

#endif
