/*
 * recent.h — the apps used last, newest first: the launcher's Recent view (Home tapped in the
 * launcher). Noted when an app starts; kept in RAM and written to the flash only when the
 * device turns off with a changed list.
 */
#ifndef PDA_OS_RECENT_H
#define PDA_OS_RECENT_H

#define RECENT_MAX 12 /* the launcher's page */
#define RECENT_FILE "/flash/recent.txt" /* a name a line */

void recent_load(void);
void recent_save(void); /* if it changed */
void recent_note(const char *app);
void recent_clear(void);
/* 0: the last one used. -1: not in the list. */
int recent_rank(const char *app);

#endif
