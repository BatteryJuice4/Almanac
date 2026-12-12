/* wheel.c — hal_wheel_level with no brightness wheel (docs/porting.md): the device was built
 * without it. */
#include "hal.h"

int hal_wheel_level(void)
{
    return -1;
}
