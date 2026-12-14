#ifndef PDA_APP_ADDRESS_H
#define PDA_APP_ADDRESS_H

#include "os/os.h"

extern const os_app_t address_app;
void address_open(int rec); /* opens Address on this contact (an addr_db.h index) */
/* Opens Address on the contact of a link (people.h). */
void address_open_person(const char *uid, const char *name);
void address_find_setup(void); /* registers Address with Find */
void address_beam_setup(void); /* registers Address to receive beamed cards */

#endif
