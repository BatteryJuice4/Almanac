/*
 * lua_user.h — our Lua build settings. lua.h includes this file last (LUA_USER_H is
 * defined for every file that includes lua.h, see firmware/shared.cmake), so these
 * override luaconf.h consistently in the Lua core and in our bindings.
 */
#ifndef PDA_LUA_USER_H
#define PDA_LUA_USER_H

/* Nested C calls (and parser nesting levels) before "C stack overflow". Lua runs on the UI
 * task's stack, so this is far below the default 200. The worst level measured on the
 * Cortex-M33 (-fstack-usage) is a string.gsub callback calling gsub again, ~0.8 KB; the
 * 55 levels allowed (the limit, plus 10% that Lua keeps for the error handler) fit the UI
 * task's stack (port/common/boot.c) with room for the OS. Keep it a multiple of 10:
 * ldo.c computes that 10% as LUAI_MAXCCALLS / 10 * 11. */
#define LUAI_MAXCCALLS 50

/* luaL_Buffer's built-in space, which lives on the C stack (luaconf.h: 512 bytes here).
 * Longer strings move to a heap box, so this only trades a little speed for stack. */
#undef LUAL_BUFFERSIZE
#define LUAL_BUFFERSIZE 128

/* Lua stack slots before "stack overflow". With the default (1,000,000) runaway recursion
 * ends as "out of memory" instead: each call level also takes an ~80-byte CallInfo, so
 * 10,000 slots (about 10,000 levels) peak near 1 MB of the 2 MB app heap. */
#undef LUAI_MAXSTACK
#define LUAI_MAXSTACK 10000

/* The watchdog's clock (lua_rt.c). Counting instructions with a hook makes the VM leave its
 * main loop for every one; instead the VM counts its jumps, loop turns and function calls
 * (a runaway program must keep doing one of them) and calls pda_lua_tick() when the count
 * runs out. Our one change to Lua's sources: lvm.c calls this, marked ALMANAC. */
struct lua_State;
extern unsigned int pda_lua_ticks;
void pda_lua_tick(struct lua_State *L);
#define luai_vmtick(L) ((void)(--pda_lua_ticks == 0 ? (pda_lua_tick(L), 0) : 0))

/* String hash seed: from the clock instead of addresses (lstate.c). */
unsigned int pda_lua_seed(void);
#define luai_makeseed(L) pda_lua_seed()

#endif
