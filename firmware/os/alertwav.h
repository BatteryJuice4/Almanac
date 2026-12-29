/*
 * alertwav.h — a recorded alert sound or ringtone (os/alertsnd.h, docs/alert-sounds.md): a
 * WAV file played on the current output (os/aout.h), the speaker or headphones, once or
 * over and over until stopped. 16-bit PCM (mono or stereo) or IMA ADPCM (mono), any rate,
 * brought to the output's 48 kHz by straight-line interpolation. Fed from the output's room
 * news (aout.c calls alertwav_output_room), so it needs no timer. Its memory is
 * hal_alert_area(); without it, there are no recorded sounds (the tune stands in).
 */
#ifndef PDA_OS_ALERTWAV_H
#define PDA_OS_ALERTWAV_H

#include <stdbool.h>
#include <stdint.h>

/* Its length in ms; 0 if this player can't play it. */
uint32_t alertwav_ms(const char *path);
/* Starts it (stopping one already playing). loop_ms: 0 plays it once; else it starts again
 * at its end until it has played that long (a ringtone, an alarm). volume 0..100. False if
 * it can't (not a WAV it reads, no memory, the output would not start). */
bool alertwav_play(const char *path, uint32_t loop_ms, int volume);
void alertwav_stop(void);
bool alertwav_playing(void);

/* From os/aout.c. */
void alertwav_output_room(void);
void alertwav_output_moved(void);

#endif /* PDA_OS_ALERTWAV_H */
