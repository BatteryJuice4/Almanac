/*
 * dbk_subs.h — Date Book's calendar subscriptions, the app side (dbk_subs.c; the files in
 * dbk_sub.h).
 */
#ifndef PDA_APP_DBK_SUBS_H
#define PDA_APP_DBK_SUBS_H

#include <stdbool.h>
#include <stdint.h>

/* Options > Subscriptions...: true if anything changed (the app loads them again). */
bool dbk_subs_page(void);
/* At the start: downloads the subscriptions due (with Wi-Fi connected) and reads again the
 * ones a month old or made in another time zone. True if any changed. Uses the Date Book
 * store: call before dbk_sub_load and dbk_db_init. */
bool dbk_subs_refresh_due(void);
/* A subscribed date's details (summary, when, description, the calendar). */
void dbk_subs_show(uint32_t ref);

#endif
