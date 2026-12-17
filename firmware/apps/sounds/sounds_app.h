/* sounds_app.h — Settings > Sounds. */
#ifndef PDA_APP_SOUNDS_H
#define PDA_APP_SOUNDS_H

#include "os/os.h"

extern const os_app_t sounds_app;

/* Asks where sound should play (os/aout.h): the outputs there now, newest first. True if the
 * user chose one. Also the launcher's Sounds button. */
bool sounds_choose_output(void);

#endif
