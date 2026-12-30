/*
 * readtext.h — Read Aloud for text an app holds in memory (Memo Pad's memo, Mail's message):
 * the text is given to os/speech.h a part at a time, in the reading voice and speed of
 * Settings ▸ Voices, and the app is told which word is heard so it can show it. The voice is
 * opened when reading starts and closed when it stops (its 2 MB of the app heap back), so the
 * app's own allocations come first: start it after them, and stop it before releasing them.
 *
 * The text must stay where it is, unchanged, while it is read: an app that lets it be edited
 * stops reading at the first change. Reader reads its books from the card itself but splits
 * them with the same readtext_part_end / readtext_part_words.
 */
#ifndef PDA_OS_READTEXT_H
#define PDA_OS_READTEXT_H

#include <stdbool.h>

#include "os/evt.h"

/* What readtext_event says happened. */
enum {
    READTEXT_NONE = 0, /* nothing for the app */
    READTEXT_WORD,     /* the word heard moved: *at, *len (len 0: none now) */
    READTEXT_END,      /* the reading stopped (the end, or the sound was taken): the voice is closed */
};

/* The voice to read with: the one chosen in Settings ▸ Voices if it is on the card, else the
 * user's language's; NULL if there is none. */
const char *readtext_voice(void);

/* Reads text[from, n) aloud. False (after telling the user why) if no voice could be opened. */
bool readtext_start(const char *text, int n, int from);
/* Stops reading and closes the voice. Nothing if it was not reading. */
void readtext_stop(void);
bool readtext_on(void);

/* An EVT_SPEECH: what it means for the app (READTEXT_*). */
int readtext_event(const evt_t *e, int *at, int *len);

/* Where a part starting at buf[0] (n bytes) is best cut: after a sentence, else a line, else a
 * space, else as long as a part may be; last: buf ends where the text does. */
int readtext_part_end(const char *buf, int n, bool last);
/* Markdown's marks and line breaks made spaces, in place and at the same length (so a word's
 * place in the part stays its place in the text). True if any word is left to say. */
bool readtext_part_words(char *t, int n);

#endif
