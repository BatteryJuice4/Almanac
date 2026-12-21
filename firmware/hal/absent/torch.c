/* torch.c — no flashlight (firmware/parts.cmake). */
#include "hal.h"

bool hal_torch_present(void)
{
    return false;
}

void hal_torch_set(int pct)
{
    (void)pct;
}

void hal_torch_flash(bool on)
{
    (void)on;
}
