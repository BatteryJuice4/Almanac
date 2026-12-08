/* camera_fake.h — the simulated camera module (camera_fake.c, docs/camera.md). */
#ifndef PDA_SIM_CAMERA_FAKE_H
#define PDA_SIM_CAMERA_FAKE_H

#include <stdbool.h>
#include <stdint.h>

void sim_camera_plugged(bool on);
bool sim_camera_on(void);
void sim_camera_from_pda(const uint8_t *data, int len);
bool sim_camera_picture(const char *name); /* tests/ui/camera/NAME.png (+ .jpg) */
void sim_camera_code(const char *text, int len);
void sim_camera_fail_next(void);
void sim_camera_garbage(void);
void sim_camera_power_off(void); /* EXP_3V3 went off: the session is gone */
void sim_camera_reboot(void);    /* restarts by itself: INFO unasked */
int32_t sim_camera_due_ms(void); /* a message to resend after 500 ms without an ACK */
void sim_camera_tick(void);

#endif
