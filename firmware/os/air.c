#include "os/air.h"

#include "hal.h"
#include "os/bt.h"
#include "os/cell.h"
#include "os/cfg.h"
#include "os/evt.h"
#include "os/exp.h"
#include "os/net.h"
#include "os/nfcbeam.h"
#include "os/part.h"
#include "pda.h"
#include "ui/form.h"

#define TAG "air"

enum { AIR_WIFI = 1, AIR_BT = 2, AIR_CELL = 4 };

bool air_on(void)
{
    return cfg_get_bool("air.on", false);
}

bool air_stops(uint32_t features)
{
    return (features & (HAL_FEAT(PDA_FEAT_MESH) | HAL_FEAT(PDA_FEAT_CELLULAR))) && air_on();
}

void air_set(bool on)
{
    if (on == air_on()) {
        return;
    }
    LOG_I(TAG, "airplane mode %s", on ? "on" : "off");
    if (on) {
        int was = (net_enabled() ? AIR_WIFI : 0) | (bt_enabled() ? AIR_BT : 0) |
                  (cell_on() ? AIR_CELL : 0);
        cfg_set_int("air.was", was);
        if (was & AIR_CELL) {
            cell_set_on(false); /* before "air.on": the modem is told to leave its network first */
        }
        if (was & AIR_WIFI) {
            net_set_enabled(false);
        }
        if (was & AIR_BT) {
            bt_set_enabled(false);
        }
        cfg_set_bool("air.on", true);
        exp_air_changed();
        part_air_changed();
    } else {
        int was = (int)cfg_get_int("air.was", 0);
        cfg_set_bool("air.on", false);
        exp_air_changed();
        part_air_changed();
        if ((was & AIR_WIFI) && !net_enabled()) {
            net_set_enabled(true);
        }
        if ((was & AIR_BT) && !bt_enabled()) {
            bt_set_enabled(true);
        }
        if (was & AIR_CELL) {
            cell_set_on(true);
        }
    }
    cfg_save();
    nfcbeam_air_changed();
    evt_post_simple(EVT_NOTIFY);
}

bool air_refuses(void)
{
    if (!air_on()) {
        return false;
    }
    ui_alert(UI_ALERT_INFO, "Airplane Mode",
             "Airplane mode is on. Turn it off first: with the launcher's plane or in Settings.", "OK");
    return true;
}
