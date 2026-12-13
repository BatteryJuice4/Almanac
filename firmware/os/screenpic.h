/*
 * screenpic.h — a picture of the screen: while the pen holds the silkscreen's Home button, any
 * button but the power one saves the whole screen as a PNG in the card's PDA/photos/, as
 * YYYY-MM-DD_HHMMSS.png (the Photos app shows it). The screen blinks; Home does nothing then.
 *
 * Not while secrets are showing: on the lock screen, while a password is asked for, and after
 * the app has shown a private record or decrypted something (until another app opens).
 */
#ifndef PDA_OS_SCREENPIC_H
#define PDA_OS_SCREENPIC_H

#include <stdbool.h>

void screenpic_take(void); /* says why if it could not */

/* Something secret is on the screen now: no pictures until the app closes. */
void screenpic_secret(void);
/* A password prompt opens (+1) or closes (-1). */
void screenpic_prompt(int delta);
/* An app starts: its screen holds no secret yet (os.c). */
void screenpic_app_started(void);

#endif
