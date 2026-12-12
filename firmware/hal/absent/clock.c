/* clock.c — hal_rtc_* with no clock chip: the time counts from the start, until it is set
 * (docs/porting.md): the device was built without it. */
#include "hal.h"

static int64_t s_start; /* the time when the chip started */

int64_t hal_rtc_get(void)
{
    return s_start + (int64_t)(hal_time_ms() / 1000);
}
void hal_rtc_set(int64_t seconds)
{
    s_start = seconds - (int64_t)(hal_time_ms() / 1000);
}
void hal_rtc_set_alarm(int64_t seconds)
{
    (void)seconds; /* the OS wakes itself by timeout */
}
