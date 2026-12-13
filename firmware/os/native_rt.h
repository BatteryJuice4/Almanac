/*
 * native_rt.h — the runtime for native apps (packages with "native": "app.bin";
 * sdk/include/pda_native.h). The counterpart of lua/lua_rt.h: it loads the app through
 * hal_native_open(), hands it events as pda_event_t and unloads it when it stops.
 *
 * Drawing: after start() and whenever the screen must be repainted, the system draws the
 * form (pda_form_draw()) and then sends PDA_EVT_REDRAW, so the app paints its own content
 * there. Native code isn't sandboxed and has no time limit: a hang or crash takes the
 * device with it (the watchdog resets it).
 */
#ifndef PDA_OS_NATIVE_RT_H
#define PDA_OS_NATIVE_RT_H

#include <stdint.h>

/* Registers the runtime with pkg.c (before pkg_scan()). */
void native_rt_init(void);

/*
 * For the board's hal_native_open(): reads the file for this device's processor
 * (native_bin_file(): app.bin, app.riscv32.bin, ...) into the app heap,
 * checks and relocates it for the address it got. Returns the entry address (Arm: Thumb
 * bit set), or 0 with `err` filled.
 */
uintptr_t native_rt_load_bin(const char *dir, const char *native, char *err, int cap);

#endif /* PDA_OS_NATIVE_RT_H */
