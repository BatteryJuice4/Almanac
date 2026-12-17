/*
 * radio.h — the CYW43439 chip, shared by Wi-Fi (radio_wifi.c) and Bluetooth (radio_bt.c).
 *
 * One "radio" task (radio_wifi.c, core 1) owns the chip: it powers it up when Wi-Fi or
 * Bluetooth is turned on and off when both are off, and runs every slow command for
 * both. BTstack and lwIP themselves run in the cyw43 async context (also core 1);
 * radio_lock() serializes calls into them from other tasks.
 */
#ifndef PDA_BOARD_RADIO_H
#define PDA_BOARD_RADIO_H

#include <stdbool.h>

#include "hal.h"

typedef enum {
    RADIO_BT_ON,
    RADIO_BT_OFF,
    RADIO_BT_SCAN,
    RADIO_BT_SEND,
    RADIO_BT_KBD_USE, /* dev, arg = 1; or arg = 0: no keyboard */
    RADIO_BT_KBD_PAIR,
    RADIO_BT_KBD_CANCEL,
    RADIO_BT_KBD_FORGET,
    RADIO_BT_PHONE_USE,  /* dev, arg = 1; or arg = 0: no phone */
    RADIO_BT_PHONE_PAIR, /* arg = 1 on, 0 off */
    RADIO_BT_PHONE_FORGET,
    RADIO_BT_LINK_REPLY, /* arg = length of the response in the buffer */
    RADIO_BT_GATT_CONNECT, /* an app's device: dev */
    RADIO_BT_GATT_DISCONNECT,
    RADIO_BT_GATT_OP, /* the operation in radio_bt.c's request (set under radio_lock) */
} radio_bt_cmd_t;

/* Any task: queues a Bluetooth command for the radio task. */
bool radio_bt_command(radio_bt_cmd_t cmd, const char *name, const hal_bt_dev_t *dev, int arg);

/* Radio task: chip power. radio_chip_up() runs bt_pico_stack_init() after a power-up. */
bool radio_chip_up(void);
void radio_chip_down_if_idle(void); /* off when neither Wi-Fi nor Bluetooth is on */

/* Any task: the async-context lock. False (and no lock) if the chip never started. */
bool radio_lock(void);
void radio_unlock(void);

/* radio_bt.c, called on the radio task. */
void bt_pico_stack_init(void); /* after each chip power-up: BTstack layers, handlers */
void bt_pico_run(radio_bt_cmd_t cmd, const char *name, const hal_bt_dev_t *dev, int arg);
bool bt_pico_is_on(void);
void bt_pico_chip_off(void);          /* the chip lost power: Bluetooth is off */
bool bt_pico_toggle_report_log(void); /* console: print keyboard reports; returns the new setting */

/* radio_a2dp.c (headphones), called from radio_bt.c under radio_lock(). */
void a2dp_pico_init(void);  /* in bt_pico_stack_init() */
void a2dp_pico_ready(void); /* Bluetooth is on */
void a2dp_pico_off(void);   /* and off */

#endif /* PDA_BOARD_RADIO_H */
