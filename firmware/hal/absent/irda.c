/* irda.c — hal_irda_* with no IrDA transceiver (docs/porting.md): the device was built without it.
 */
#include "hal.h"

bool hal_irda_present(void)
{
    return false;
}
void hal_irda_power(bool on)
{
    (void)on;
}
bool hal_irda_send(const uint8_t *data, int len)
{
    (void)data;
    (void)len;
    return false;
}
int hal_irda_read(uint8_t *out, int cap)
{
    (void)out;
    (void)cap;
    return 0;
}
