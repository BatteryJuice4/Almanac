#include "os/bt.h"

#include "hal.h"
#include "os/cfg.h"

#define TAG "bt"

void bt_init(void)
{
    if (bt_enabled()) {
        LOG_I(TAG, "Bluetooth is on: starting it");
        hal_bt_on(bt_name());
    }
}

bool bt_enabled(void)
{
    return cfg_get_bool("bt.on", false);
}

void bt_set_enabled(bool on)
{
    cfg_set_bool("bt.on", on);
    cfg_save();
    if (on) {
        hal_bt_on(bt_name());
    } else {
        hal_bt_off();
    }
}

const char *bt_name(void)
{
    const char *n = cfg_get_str("bt.name", "");
    return n[0] ? n : BT_DEFAULT_NAME;
}

void bt_set_name(const char *name)
{
    while (*name == ' ') {
        name++;
    }
    cfg_set_str("bt.name", name);
    cfg_save();
    if (hal_bt_state() != HAL_BT_OFF) {
        hal_bt_on(bt_name()); /* renames */
    }
}
