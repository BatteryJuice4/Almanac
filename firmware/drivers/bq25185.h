/*
 * bq25185.h — what the TI BQ25185 charger's status pins mean (datasheet SLUSF65B,
 * 6.3.10 and Table 6-2), turned into HAL_PWR_* flags. Header only, no hardware access:
 * the board reads the pins (Rev 0: TCA8418 inputs, drivers/power_bq25185.c) and the host
 * unit test checks the table.
 *
 *   STAT1 STAT2
 *   HIGH  HIGH  charge done, charger asleep (no input), or charging disabled
 *   HIGH  LOW   charging (including an automatic recharge)
 *   LOW   HIGH  recoverable fault: input overvoltage, battery too hot or cold, thermal
 *               shutdown, system short
 *   LOW   LOW   latched fault: ILIM/ISET pin short, battery overcurrent, safety timer
 *
 * HIGH/HIGH is the same on battery alone and when full on outside power, so the board
 * also needs to know whether USB or the pad is present (pins.h TCA_VBUS_DET, TCA_QI_STAT).
 * Anything but HIGH/HIGH means the charger has an input; if neither sense line says so
 * (one not fitted), it is counted as USB.
 *
 * With no battery the charger keeps charging BAT's capacitor and STAT2 toggles (6.3.10);
 * the board notices that and reports the input alone (no CHARGING / FULL).
 */
#ifndef PDA_DRIVERS_BQ25185_H
#define PDA_DRIVERS_BQ25185_H

#include <stdbool.h>

#include "hal.h"

static inline unsigned bq25185_flags(bool stat1, bool stat2, bool usb, bool pad)
{
    unsigned f = (usb ? HAL_PWR_USB : 0u) | (pad ? HAL_PWR_WIRELESS : 0u);
    if (stat1 && stat2) {
        return f ? f | HAL_PWR_FULL : 0u; /* done on outside power, or on battery */
    }
    if (!f) {
        f = HAL_PWR_USB; /* the charger has an input we cannot see */
    }
    return f | (stat1 ? HAL_PWR_CHARGING : HAL_PWR_FAULT);
}

#endif /* PDA_DRIVERS_BQ25185_H */
