/* power.c — hal_power_source and hal_battery_mv with nothing that measures them (docs/porting.md):
 * the device was built without it. */
#include "hal.h"

unsigned hal_power_source(void)
{
    return 0;
}
int hal_battery_mv(void)
{
    return -1;
}
