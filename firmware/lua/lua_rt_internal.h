/* lua_rt_internal.h — shared between the Lua runtime (lua_rt.c) and its pda module. */
#ifndef PDA_LUA_RT_INTERNAL_H
#define PDA_LUA_RT_INTERNAL_H

#include <stdbool.h>

#include "lua.h"

/* Opens the `pda` module (lua_pda.c) and leaves it on the stack. */
int luaopen_pda(lua_State *L);

/* Pushes a control's value for app.control(id, value) as Lua sees it: true for a button,
 * a boolean for check boxes and push buttons, a 1-based index for lists and popups, the
 * text for fields. */
void lpda_push_control_value(lua_State *L, int id, int raw);
bool lpda_is_table(lua_State *L, int id);
/* Pushes what else app.control() gets (a table's column, 1-based); returns how many. */
int lpda_push_control_extra(lua_State *L, int id, int x);

/* Runs fn(L) with `arg` as a light userdata: inside the app's running code directly,
 * otherwise protected like an app callback. False if the app stopped. */
bool lua_rt_callback(lua_CFunction fn, void *arg);

/* The watchdog does not count time the app spends waiting in a modal dialog. */
void lua_rt_watchdog_pause(void);
void lua_rt_watchdog_resume(void);
/* The app shows it is alive (pda.progress_set): the callback's time starts again. */
void lua_rt_watchdog_kick(void);

#endif /* PDA_LUA_RT_INTERNAL_H */
