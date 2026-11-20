/* lua_rt_internal.h — shared between the Lua runtime (lua_rt.c) and its pda module. */
#ifndef PDA_LUA_RT_INTERNAL_H
#define PDA_LUA_RT_INTERNAL_H

#include "lua.h"

/* Opens the `pda` module (lua_pda.c) and leaves it on the stack. */
int luaopen_pda(lua_State *L);

/* Pushes a control's value for app.control(id, value) as Lua sees it: true for a button,
 * a boolean for check boxes and push buttons, a 1-based index for lists and popups, the
 * text for fields. */
void lpda_push_control_value(lua_State *L, int id, int raw);

/* The watchdog does not count time the app spends waiting in a modal dialog. */
void lua_rt_watchdog_pause(void);
void lua_rt_watchdog_resume(void);

#endif /* PDA_LUA_RT_INTERNAL_H */
