/* usb.c — hal_usb_* with no USB device port (docs/porting.md): the device was built without it. */
#include "hal.h"

bool hal_usb_host_present(void)
{
    return false;
}
bool hal_usb_share_card(bool share)
{
    (void)share;
    return false;
}
