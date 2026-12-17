/* port_cfg.h — the RP2350 port's own settings (hal/port.h says what each one is). */
#ifndef PDA_PORT_CFG_H
#define PDA_PORT_CFG_H

#include "hardware/psram.h"
#include "pico/platform.h"

#define PORT_HAL_VERSION 5
#define PORT_NAME        "RP2350"
extern char __flash_binary_start[], __flash_binary_end[]; /* pico-sdk's linker script */
#define PORT_IS_CONST(p) \
    ((const char *)(p) >= __flash_binary_start && (const char *)(p) < __flash_binary_end)
#define PORT_BIG(name)   __uninitialized_psram(name)
#define PORT_KEEP(var)   __persistent_data(var) /* SRAM0, kept through Pstate (pstate.c) */

/* The UI task also runs Lua apps. Their worst case (55 nested C calls, lua/lua_user.h)
 * needs ~45 KB on the Cortex-M33; the rest is for the OS and dialogs. */
#define PORT_UI_STACK_BYTES (56 * 1024)

#endif
