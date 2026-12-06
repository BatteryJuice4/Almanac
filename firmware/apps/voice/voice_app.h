#ifndef PDA_APP_VOICE_APP_H
#define PDA_APP_VOICE_APP_H

#include "os/os.h"

extern const os_app_t voice_app;

/* From Memo Pad, before switching to Voice Memo: record a voice note, link it at the end
 * of memo `memo_name` and go back to it; or play the recording `file` (in PDA/voice). */
void voice_record_for_memo(const char *memo_name);
void voice_play_file(const char *file);

#endif
