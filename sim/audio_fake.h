/* audio_fake.h — the simulated audio module, and the camera module's microphone
 * (audio_fake.c, docs/audio.md). */
#ifndef PDA_SIM_AUDIO_FAKE_H
#define PDA_SIM_AUDIO_FAKE_H

#include <stdbool.h>
#include <stdint.h>

/* caps: AUD_CAP_*; 0 = nothing plugged in that speaks the audio link. */
void sim_audio_plugged(bool on, uint8_t caps, const char *name);
bool sim_audio_on(void);                                       /* the audio module (its own UART) */
void sim_audio_from_pda(const uint8_t *data, int len);         /* the audio module's UART */
bool sim_audio_frame(uint8_t type, const uint8_t *p, int len); /* from the camera module */
void sim_audio_power_off(void);
int32_t sim_audio_due_ms(void);
void sim_audio_tick(void);
/* Script commands `audio ...`; false with *why on a failed check. */
bool sim_audio_command(int argc, char **argv, const char **why);

#endif
