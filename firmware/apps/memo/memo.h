#ifndef PDA_APP_MEMO_H
#define PDA_APP_MEMO_H

#include "os/os.h"

extern const os_app_t memo_app;
void memo_find_setup(void); /* registers Memo Pad with Find */
void memo_beam_setup(void); /* registers Memo Pad to receive beamed memos */

#endif
