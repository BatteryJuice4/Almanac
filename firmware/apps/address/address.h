#ifndef PDA_APP_ADDRESS_H
#define PDA_APP_ADDRESS_H

#include "os/os.h"

extern const os_app_t address_app;
void address_open(int rec); /* opens Address on this contact (an addr_db.h index) */
/* Opens Address on the contact of a link (people.h). */
void address_open_person(const char *uid, const char *name);
void address_new_with(const char *phone); /* a new card with this number */
/* The name of a number's owner (addr_who.c); false if there is none, or it is private. */
bool address_who(const char *number, char *name, int cap);
/* The ringtone and text tone (os/alertsnd.h specs, "" each if none) of the card with the
 * number: alertsnd_set_contacts' lookup. False if no card has it. */
bool address_tones(const char *number, char *ring, char *text, int cap);
void address_find_setup(void); /* registers Address with Find */
void address_beam_setup(void); /* registers Address to receive beamed cards */

#endif
