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
 *     LUA_RT_STEP_LIMIT loop turns and calls where time does not pass, as in the headless
 *     simulator); the calls made for one event or redraw (each table cell, each gadget,
 *     then the app's handler) share that budget;
 *   - drawing is clipped to the app area.
 */
#ifndef PDA_LUA_RT_H
#define PDA_LUA_RT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "os/evt.h"

#define LUA_RT_TIME_MS    5000u
#define LUA_RT_STEP_LIMIT 60000000u

/* Registers the runtime with the package manager (call once at boot). */
void lua_rt_init(void);

/* os_app_t entry points shared by every package. */
void lua_rt_start(void);
void lua_rt_handle(const evt_t *e);
void lua_rt_stop(void);

/* The arena lent to the voice reading aloud (os/speech.c) while no Lua app runs: NULL if one
 * does. A Lua app starting takes it back (speech_reclaim). */
void *lua_rt_lend(size_t *size);
void lua_rt_unlend(void);

/* ---- Tests and diagnostics ---- */
/* Replaces the error alert (tests): the message the user would see. */
void lua_rt_set_error_hook(void (*fn)(const char *title, const char *msg));
void lua_rt_set_limits(uint32_t step_limit, uint32_t time_ms);
/* Runs the app whose package folder is `dir` with id `id` (tests): like lua_rt_start. */
bool lua_rt_start_dir(const char *id, const char *title, const char *dir);
bool lua_rt_alive(void);
size_t lua_rt_heap_peak(void);
size_t lua_rt_heap_used(size_t *size); /* now, and the arena's size (while alive) */

/* ---- Debugging (the simulator and Almanac Studio; the device never sets it) ---- */
struct lua_State;
struct lua_Debug;
/* Called before every line of the app runs (Lua's line hook). To stop there for as long
 * as it likes (sim/debug.c) it pauses the watchdog itself: doing that for it on every line
 * (two readings of the clock) made apps with a breakpoint set 40 times slower. NULL turns it off, and the
 * app runs at full speed again. Any thread; a running app notices within a few thousand
 * instructions. */
typedef void (*lua_rt_line_hook_t)(struct lua_State *L, struct lua_Debug *ar);
void lua_rt_set_line_hook(lua_rt_line_hook_t fn);
const char *lua_rt_app_id(void); /* the running package's id, or "" */
/* "app.<name>" if the function at idx is one of the app table's entries (the runtime
 * calls those directly, so Lua knows no name for them). */
bool lua_rt_app_function_name(struct lua_State *L, int idx, char *out, size_t cap);
/* Called before the runtime calls app.<name>; its arguments are the top nargs values of L. */
typedef void (*lua_rt_call_hook_t)(struct lua_State *L, const char *name, int nargs);
void lua_rt_set_call_hook(lua_rt_call_hook_t fn);
/* The running app's state with its app table pushed, or NULL (nothing pushed): to look at
 * its variables while it waits. OS thread only. */
struct lua_State *lua_rt_look(void);

#endif /* PDA_LUA_RT_H */
