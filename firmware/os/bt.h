/*
 * bt.h — the user's Bluetooth: the On/Off choice and the name other devices see.
 *
 * "bt.on" (OS settings) is the user's choice; deep sleep turns the radio off without
 * changing it, and bt_init() turns it back on at start (cold boot, or waking from deep
 * sleep, which restarts the OS). "bt.name" is what other Pico PDAs show when beaming.
 */
#ifndef PDA_OS_BT_H
#define PDA_OS_BT_H

#include <stdbool.h>

#define BT_DEFAULT_NAME "Pico PDA"

void bt_init(void);
bool bt_enabled(void);
void bt_set_enabled(bool on); /* saves the choice and powers Bluetooth on or off */
const char *bt_name(void);
void bt_set_name(const char *name); /* saves; blank = the default */

#endif /* PDA_OS_BT_H */
