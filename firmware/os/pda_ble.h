/*
 * pda_ble.h — the system side of pda.h's Bluetooth LE for apps (revision 50; pda_ble.c).
 */
#ifndef PDA_OS_PDA_BLE_H
#define PDA_OS_PDA_BLE_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "pda.h"

#define PDA_BLE_PERM_FILE "/flash/bleperm.txt"

/* The user's answer about app `id`: 1 allowed, 0 refused, -1 never asked (-1 in set: ask
 * again). */
int pda_ble_perm(const char *id);
void pda_ble_set_perm(const char *id, int allowed);

/* "180d", "0x180D", "0000180d-0000-1000-8000-00805f9b34fb" or 32 hex digits. */
bool pda_ble_uuid_parse(const char *s, uint8_t out[16]);
/* The short form for one on the Bluetooth base ("180d"), else all 36 characters. */
void pda_ble_uuid_text(const uint8_t u[16], char out[PDA_BLE_UUID_MAX]);

/* From os_sys_handle(): Bluetooth's events, also while a dialog is open. */
void pda_ble_handle(const evt_t *e);
bool pda_ble_news(pda_event_t *out);
void pda_ble_remind(void);
void pda_ble_app_stopped(void);

#endif
