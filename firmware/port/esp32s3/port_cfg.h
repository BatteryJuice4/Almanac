/* port_cfg.h — the ESP32-S3 port's own settings (hal/port.h says what each one is). */
#ifndef PDA_PORT_CFG_H
#define PDA_PORT_CFG_H

#if __has_include("esp_attr.h")
#include "esp_attr.h"
#endif

#include "esp_memory_utils.h"

#define PORT_HAL_VERSION 6
#define PORT_IS_CONST(p) esp_ptr_in_drom(p)
#define PORT_NAME        "ESP32-S3"
#define PORT_BIG(name)   EXT_RAM_NOINIT_ATTR
#define PORT_KEEP(var)   RTC_NOINIT_ATTR var /* RTC slow memory, kept in deep sleep */

/* More than the RP2350's 56 KB: Xtensa's calls save registers in windows on the stack.
 * A guess, to be measured with the deepest Lua call (tests/unit/test_lua.c) on a board. */
#define PORT_UI_STACK_BYTES (72 * 1024)

#endif
