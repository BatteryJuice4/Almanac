/*
 * announce.h — things said aloud without the screen reader (Settings ▸ Speak Aloud): the time
 * when Volume down is held, texts and mail as they arrive, alarms and reminders as they ring.
 * In the reading voice (Settings ▸ Voices), through the screen reader's (os/screenrd.h); while
 * the screen is on only (a voice takes a second to open, and memory).
 */
#ifndef PDA_OS_ANNOUNCE_H
#define PDA_OS_ANNOUNCE_H
#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"

#define ANNOUNCE_HOLD_MS 1000 /* Volume down held this long: the time */

void announce_init(void); /* reads the settings */
bool announce_time_on(void);   /* "speak.time" */
bool announce_msgs_on(void);   /* "speak.msgs" */
bool announce_remind_on(void); /* "speak.remind" */
void announce_set(bool time, bool msgs, bool remind); /* and saves */

/* A text or mail arrived: says `text` if "speak.msgs". */
void announce_msg(const char *text);
/* An alarm or reminder rings: says `text` if "speak.remind", before its sound (a tap stops
 * it; 15 s at most). */
void announce_remind(const char *text);

/* os_sys_handle: Volume down's press and release while "speak.time". ANNOUNCE_VOLUME: a short
 * press, let go: step the volume down now. */
enum { ANNOUNCE_NOT, ANNOUNCE_TAKEN, ANNOUNCE_VOLUME };
int announce_key(const evt_t *e);
int32_t announce_wait_ms(void); /* until the hold is long enough, -1 none */
void announce_tick(void);       /* held long enough: the time and date said */
/* The time and date as said ("9:41 AM, Wed, Dec 30, 2026"). */
void announce_time_text(char *out, int cap);
#endif
