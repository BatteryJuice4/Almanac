/* words.h — Settings > Words: word suggestions, spelling correction, the lists in use and
 * the user's own words (words.c; os/words.h, docs/words.md). */
#ifndef PDA_APP_WORDS_H
#define PDA_APP_WORDS_H

#include "os/os.h"

extern const os_app_t words_app; /* hidden; opened from Settings and Language */
extern const os_app_t shortcuts_app; /* hidden; text shortcuts (os/shortcuts.h) */

#endif
