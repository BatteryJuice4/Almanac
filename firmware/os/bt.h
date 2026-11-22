/*
 * bt.h — the user's Bluetooth: the On/Off choice and the name other devices see.
 *
 * "bt.on" (OS settings) is the user's choice; deep sleep turns the radio off without
 * changing it, and bt_init() turns it back on at start (cold boot, or waking from deep
 * sleep, which restarts the OS). "bt.name" is what other Pico PDAs show when beaming.
 * "bt.kbd" is the paired keyboard ("aa:bb:cc:dd:ee:ff TYPE NAME"); its pairing keys are
 * kept by the Bluetooth stack.
 */
#ifndef PDA_OS_BT_H
#define PDA_OS_BT_H

#include <stdbool.h>

#include "hal.h"

#define BT_DEFAULT_NAME "Pico PDA"

void bt_init(void);
bool bt_enabled(void);
void bt_set_enabled(bool on); /* saves the choice and powers Bluetooth on or off */
const char *bt_name(void);
void bt_set_name(const char *name); /* saves; blank = the default */

/* The paired keyboard; false if there is none. */
bool bt_keyboard(hal_bt_dev_t *out);
void bt_keyboard_paired(const hal_bt_dev_t *kb); /* saves it (after HAL_BT_EV_PAIRED OK) */
void bt_keyboard_forget(void);                   /* unpairs and forgets it */

/* The paired phone ("bt.phone", same format); false if there is none. */
bool bt_phone(hal_bt_dev_t *out);
void bt_phone_paired(const hal_bt_dev_t *phone); /* saves it (after HAL_BT_EV_PHONE_PAIRED OK) */
void bt_phone_forget(void);

#endif /* PDA_OS_BT_H */
