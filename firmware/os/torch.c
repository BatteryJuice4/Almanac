/* torch.c — the flashlight (torch.h). */
#include "os/torch.h"

#include "hal.h"
#include "os/cfg.h"

#define TAG "torch"

static const int k_pct[TORCH_LEVELS + 1] = {0, 20, 50, 100};
static bool s_on;

bool torch_present(void)
{
    return hal_torch_present();
}

bool torch_on(void)
{
    return s_on;
}

int torch_level(void)
{
    int l = cfg_get_int("torch.level", 2);
    return l < 1 ? 1 : l > TORCH_LEVELS ? TORCH_LEVELS : l;
}

int torch_pct(void)
{
    return s_on ? k_pct[torch_level()] : 0;
}

void torch_set(bool on)
{
    on = on && torch_present();
    if (on == s_on) {
        return;
    }
    s_on = on;
    hal_torch_set(torch_pct());
    LOG_I(TAG, "%s", on ? "on" : "off");
}

void torch_toggle(void)
{
    torch_set(!s_on);
}

void torch_set_level(int level)
{
    level = level < 1 ? 1 : level > TORCH_LEVELS ? TORCH_LEVELS : level;
    cfg_set_int("torch.level", level);
    if (s_on) {
        hal_torch_set(torch_pct());
    }
}

void torch_flash(bool on)
{
    if (torch_present()) {
        hal_torch_flash(on);
    }
}
