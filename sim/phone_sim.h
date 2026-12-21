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
/* The lid screen's kind (script `lid kind memory|epaper|epaperlit`), its light (0-100) and the
 * e-paper's full refreshes since the start. */
void sim_lid_kind(hal_lid_kind_t kind, bool lit);
int sim_lid_light(void);
unsigned sim_lid_refreshes(void);
/* The whole phone, 0xRRGGBB, with the keys held down dark. */
const uint32_t *sim_phone_body(void);
int sim_phone_key_at(int x, int y); /* KEY_NONE: none there */
/* The flashlight (hal_torch_*): fitted or not (--builtin torch; the phone has one), and now. */
void sim_torch_fit(bool on);
int sim_torch(void);      /* the steady light, 0-100 */
bool sim_torch_flash(void); /* the photo flash is on */
unsigned sim_torch_flashes(void); /* photo flashes since the start */

#endif
