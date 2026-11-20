/*
 * lua_rt.h — runs Lua app packages (os/pkg.h) on the pda.h API.
 *
 * Each app gets a fresh Lua 5.4 state in the whole Lua arena (lua/lua_heap.h), closed
 * when it stops. The sandbox offers the base, string, table, math, utf8 and coroutine
 * libraries and the `pda` module (lua/lua_pda.c); no io, os, debug or package library,
 * no bytecode, no file access outside the app's own folder (read-only package files via
 * require). Every call into the app is protected:
 *   - errors (including out of memory and C stack overflow) stop the app with an alert
 *     naming the problem and return to the launcher;
 *   - a watchdog stops a callback that runs too long (LUA_RT_TIME_MS of real time, or
 *     LUA_RT_INSN_LIMIT VM instructions where time does not pass, as in the headless
 *     simulator);
 *   - drawing is clipped to the app area.
 */
#ifndef PDA_LUA_RT_H
#define PDA_LUA_RT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "os/evt.h"

#define LUA_RT_TIME_MS    5000u
#define LUA_RT_INSN_LIMIT 200000000u

/* Registers the runtime with the package manager (call once at boot). */
void lua_rt_init(void);

/* os_app_t entry points shared by every package. */
void lua_rt_start(void);
void lua_rt_handle(const evt_t *e);
void lua_rt_stop(void);

/* ---- Tests and diagnostics ---- */
/* Replaces the error alert (tests): the message the user would see. */
void lua_rt_set_error_hook(void (*fn)(const char *title, const char *msg));
void lua_rt_set_limits(uint32_t insn_limit, uint32_t time_ms);
/* Runs the app whose package folder is `dir` with id `id` (tests): like lua_rt_start. */
bool lua_rt_start_dir(const char *id, const char *title, const char *dir);
bool lua_rt_alive(void);
size_t lua_rt_heap_peak(void);

#endif /* PDA_LUA_RT_H */
