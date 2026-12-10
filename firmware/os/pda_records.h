/*
 * pda_records.h — the built-in apps' records for card apps (pda.h revision 31,
 * os/pda_records.c): the pda_record* calls are declared in pda.h; these are for the OS.
 */
#ifndef PDA_OS_PDA_RECORDS_H
#define PDA_OS_PDA_RECORDS_H

#define PDA_RECORDS_PERM_FILE "/flash/recperm.txt"

/* The user's answer for app `id`: 1 allowed, 0 refused, -1 never asked. */
int pda_records_perm(const char *id);
/* Keeps an answer (1 or 0), or forgets it (-1: asked again next time). */
void pda_records_set_perm(const char *id, int allowed);
/* The running app stopped (its manifest is read again for the next one). */
void pda_records_app_stopped(void);

#endif
