/*
 * light.c — the front light follows the brightness wheel (light.h).
 */
#include "os/light.h"

#include "hal.h"
#include "os/cfg.h"

#define LIGHT_KEY     "light.level"
#define LIGHT_DEFAULT 0 /* a reflective panel reads without light */

static int s_level;

static int clamp(int v)
{
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

static void set(int level)
{
    s_level = clamp(level);
    hal_light_set(s_level);
}

void light_init(void)
{
    int w = hal_wheel_level();
    set(w >= 0 ? w : (int)cfg_get_int(LIGHT_KEY, LIGHT_DEFAULT));
}

bool light_handle(const evt_t *e)
{
    if (e->type == EVT_WHEEL) {
        set(e->ctl.value);
        if (cfg_get_int(LIGHT_KEY, LIGHT_DEFAULT) != s_level) {
            cfg_set_int(LIGHT_KEY, s_level); /* written with the next cfg_save */
        }
    }
    return false;
}

void light_off(void)
{
    hal_light_set(0);
}

int light_level(void)
{
    return s_level;
}
