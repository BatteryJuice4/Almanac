/*
 * pda_docread.h — reading the card's documents (pda.h revision 32, os/pda_docread.c):
 * the pda_doc_* calls are declared in pda.h; these are for the OS.
 */
#ifndef PDA_OS_PDA_DOCREAD_H
#define PDA_OS_PDA_DOCREAD_H

#define PDA_TRACKS_PERM_FILE "/flash/trackperm.txt"

/* The user's answer about app `id` reading the GPS tracks: 1 allowed, 0 refused, -1 never
 * asked. */
int pda_tracks_perm(const char *id);
/* Keeps an answer (1 or 0), or forgets it (-1: asked again next time). */
void pda_tracks_set_perm(const char *id, int allowed);
/* The running app stopped (its manifest is read again for the next one). */
void pda_docread_app_stopped(void);

#endif
