#ifndef PDA_APP_TODO_H
#define PDA_APP_TODO_H

#include "os/os.h"

extern const os_app_t todo_app;
void todo_find_setup(void); /* registers To Do with Find */
void todo_beam_setup(void); /* registers To Do to receive beamed items */

#endif
