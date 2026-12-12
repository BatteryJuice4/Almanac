/* light.c — hal_light_set with no front light (docs/porting.md): the device was built without it.
 */
#include "hal.h"

void hal_light_set(int pct)
{
    (void)pct;
}
