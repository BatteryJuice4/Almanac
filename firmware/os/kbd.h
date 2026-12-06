/*
 * kbd.h — the keyboard sled (docs/keyboard.md): a thumb keyboard on the expansion
 * connector. Its MCU sends USB HID boot reports over the module UART (os/kbd_proto.h);
 * they go to os/hidkey.c like a Bluetooth keyboard's, so typing works in every app. No
 * app of its own.
 *
 * The OS calls kbd_handle() for EVT_EXP, and kbd_sleep() just before turning off: the
 * sled then wakes the PDA through the module INT on the next key (that key is not typed).
 * Waking restarts the OS, which greets the sled again (KBD_HELLO).
 */
#ifndef PDA_OS_KBD_H
#define PDA_OS_KBD_H

#include <stdbool.h>

#include "os/evt.h"
#include "os/kbd_proto.h"

/* The sled is plugged in and identified. */
bool kbd_present(void);
/* What it said about itself (NULL until it has answered KBD_HELLO). */
const kbd_info_t *kbd_info(void);
/* Frames refused (CRC, length) since it was plugged in. */
unsigned kbd_bad_frames(void);

/* The OS turns off: tells the sled. */
void kbd_sleep(void);
/* Turning off did not happen after all: greets it again. */
void kbd_wake(void);

/* EVT_EXP from the OS; true if used up. Also sends the Caps Lock light after typing. */
bool kbd_handle(const evt_t *e);

#endif
