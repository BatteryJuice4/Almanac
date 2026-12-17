#ifndef PDA_APP_MEMO_H
#define PDA_APP_MEMO_H

#include "os/os.h"

extern const os_app_t memo_app;

/* A small note over any app, saved as a new memo (memo_quick.c). */
void memo_quick_note(void);
void memo_quick_saved(void); /* Memo Pad's list shows a memo saved meanwhile */
void memo_find_setup(void); /* registers Memo Pad with Find */
void memo_beam_setup(void); /* registers Memo Pad to receive beamed memos */
/* Opens memo `name` (its file name) when Memo Pad next starts (Voice Memo going back). */
void memo_open(const char *name);

#endif
