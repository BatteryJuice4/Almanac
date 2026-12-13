/* native.c — hal_native_* on a chip native apps can't be made for
 * (docs/porting.md): the device was built without it. */
#include <stdio.h>

#include "hal.h"

const pda_app_t *hal_native_open(const char *dir, const char *native,
                                 const struct pda_api_table *table, char *err, int cap)
{
    (void)dir;
    (void)native;
    (void)table;
    snprintf(err, (size_t)cap, "This device can't run this kind of app");
    return NULL;
}
void hal_native_close(void) {}
int hal_native_machine(void)
{
    return -1;
}
