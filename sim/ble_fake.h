/*
 * ble_fake.h — the simulated Bluetooth LE device apps connect to (ble_fake.c).
 */
#ifndef PDA_SIM_BLE_FAKE_H
#define PDA_SIM_BLE_FAKE_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"

void sim_ble_advert(hal_bt_dev_t *band); /* the services the Fitness Band advertises */
void sim_ble_bt_off(void);               /* Bluetooth went off: the device is gone */
void sim_ble_tick(void);
int32_t sim_ble_due_ms(void);            /* ms until something is due, -1: nothing */
bool sim_ble_command(int argc, char **argv, const char **why);

#endif
