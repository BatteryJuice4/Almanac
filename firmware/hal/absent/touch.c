/* touch.c — hal_touch_* with no touch screen, or one that needs no calibration (docs/porting.md):
 * the device was built without it. */
#include "hal.h"

bool hal_touch_needs_cal(void)
{
    return false;
}
void hal_touch_raw(bool on)
{
    (void)on;
}
bool hal_touch_set_cal(const int32_t raw[6], const int32_t px[6])
{
    (void)raw;
    (void)px;
    return false;
}
