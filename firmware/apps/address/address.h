#ifndef PDA_APP_ADDRESS_H
#define PDA_APP_ADDRESS_H

#include "os/os.h"

extern const os_app_t address_app;
void address_find_setup(void); /* registers Address with Find */
void address_beam_setup(void); /* registers Address to receive beamed cards */

#endif
