#include "lua/lua_rt.h"

#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "lauxlib.h"
#include "lua.h"
#include "lua/lua_heap.h"
#include "lua/lua_rt_internal.h"
#include "lualib.h"
#include "os/applog.h"
#include "os/part.h"
#include "os/os.h"
#include "os/pda_rt.h"
#include "os/pkg.h"
#include "os/speech.h"
#include "ui/form.h"

_Static_assert(LUAI_MAXSTACK == 10000, "lua_user.h is not in effect");

#define TAG       "lua"
#define TICKS     500  /* loop turns and calls between watchdog checks */
#define MSG_MAX   200  /* error text shown in the alert */

static lua_heap_t s_heap;
static lua_State *s_L;
static int s_app_ref = LUA_NOREF;
static bool s_dead;
static bool s_stopping; /* in app.stop(): an error is only logged */
static char s_id[PKG_ID_MAX + 1];
static char s_title[32];
static char s_dir[HAL_FS_PATH_MAX];

static uint32_t s_steps, s_step_limit = LUA_RT_STEP_LIMIT, s_time_limit = LUA_RT_TIME_MS;
static uint64_t s_t0, s_paused_at;
static bool s_armed, s_tripped;
static int s_pause_depth;

static jmp_buf s_jmp;
static bool s_jmp_armed;

static void (*s_error_hook)(const char *title, const char *msg);
static _Atomic(lua_rt_line_hook_t) s_line_hook; /* a debugger (simulator only) */
static lua_rt_call_hook_t s_call_hook;         /* and what it is told of calls */

/* ---- Memory ---------------------------------------------------------------------------- */

static void *l_alloc(void *ud, void *ptr, size_t osize, size_t nsize)
{
    (void)ud;
    (void)osize;
    if (nsize == 0) {
        lh_free(&s_heap, ptr);
        return NULL;
    }
    return lh_realloc(&s_heap, ptr, nsize);
}

unsigned int pda_lua_seed(void)
{
    return (unsigned int)(hal_time_ms() * 2654435761u) ^ (unsigned int)hal_rtc_get();
}

/* ---- Watchdog -------------------------------------------------------------------------- */

unsigned int pda_lua_ticks = TICKS; /* counted down by the VM (lua_user.h) */

static void hook(lua_State *L, lua_Debug *ar)
{
    if (ar->event == LUA_HOOKLINE) {
        /* A debugger may stop the app here. */
        lua_rt_line_hook_t fn = s_line_hook;
        if (fn && s_armed && !s_tripped && !s_pause_depth) {
            fn(L, ar);
        }
        if (!s_line_hook && !s_tripped) {
            lua_sethook(L, NULL, 0, 0); /* full speed again */
        }
        return;
    }
    if (s_tripped) {
        /* Fail at every instruction, so an app that catches the error with pcall() is
         * unwound one level at a time instead of carrying on. */
        luaL_error(L, "not responding (stopped after %d s)", (int)(s_time_limit / 1000));
    }
}

/* The VM has done TICKS loop turns or calls in L. No hook is set while all is well: the
 * VM then runs at full speed. */
void pda_lua_tick(lua_State *L)
{
    pda_lua_ticks = TICKS;
    if (!s_armed || s_pause_depth) {
        return;
    }
    s_steps += TICKS;
    if (!s_tripped && (s_steps >= s_step_limit || hal_time_ms() - s_t0 >= s_time_limit)) {
        s_tripped = true;
        LOG_W(TAG, "%s: watchdog after %u steps", s_id, (unsigned)s_steps); /* LOG_ is printf */
    }
    if (s_tripped) {
        /* in every coroutine that goes on running, at once */
        pda_lua_ticks = 1;
        lua_sethook(L, hook, LUA_MASKCOUNT, 1);
    } else if (s_line_hook && !(lua_gethookmask(L) & LUA_MASKLINE)) {
        lua_sethook(L, hook, LUA_MASKLINE, 0); /* a debugger just asked */
    }
}

static void watchdog_arm(lua_State *L)
{
    s_steps = 0;
    pda_lua_ticks = TICKS;
    s_t0 = hal_time_ms();
    s_tripped = false;
    s_pause_depth = 0;
    s_armed = true;
    lua_sethook(L, s_line_hook ? hook : NULL, s_line_hook ? LUA_MASKLINE : 0, 0);
}

void lua_rt_set_line_hook(lua_rt_line_hook_t fn)
{
    s_line_hook = fn;
}

void lua_rt_set_call_hook(lua_rt_call_hook_t fn)
{
    s_call_hook = fn;
}

lua_State *lua_rt_look(void)
{
    if (!lua_rt_alive() || s_app_ref == LUA_NOREF || !lua_checkstack(s_L, 8)) {
        return NULL;
    }
    lua_rawgeti(s_L, LUA_REGISTRYINDEX, s_app_ref);
    return s_L;
}

const char *lua_rt_app_id(void)
{
    return s_L ? s_id : "";
}

bool lua_rt_app_function_name(lua_State *L, int idx, char *out, size_t cap)
{
    if (s_app_ref == LUA_NOREF || !lua_checkstack(L, 3)) {
        return false;
    }
    idx = lua_absindex(L, idx);
    if (lua_rawgeti(L, LUA_REGISTRYINDEX, s_app_ref) != LUA_TTABLE) {
        lua_pop(L, 1);
        return false;
    }
    lua_pushnil(L);
    while (lua_next(L, -2)) {
        if (lua_type(L, -2) == LUA_TSTRING && lua_rawequal(L, -1, idx)) {
            snprintf(out, cap, "app.%s", lua_tostring(L, -2));
            lua_pop(L, 3);
            return true;
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return false;
}

void lua_rt_watchdog_pause(void)
{
    if (s_pause_depth++ == 0) {
        s_paused_at = hal_time_ms();
    }
}

void lua_rt_watchdog_kick(void)
{
    if (s_armed && !s_tripped) {
        s_steps = 0;
        s_t0 = hal_time_ms();
        if (s_pause_depth) {
            s_paused_at = s_t0;
        }
    }
}

void lua_rt_watchdog_resume(void)
{
    if (s_pause_depth > 0 && --s_pause_depth == 0) {
        s_t0 += hal_time_ms() - s_paused_at;
    }
}

/* ---- Failure --------------------------------------------------------------------------- */

static int panic(lua_State *L)
{
    LOG_E(TAG, "panic: %s", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
    if (s_jmp_armed) {
        longjmp(s_jmp, 1);
    }
    return 0;
}

static void warn_fn(void *ud, const char *msg, int tocont)
{
    (void)ud;
    (void)tocont;
    if (msg[0] != '@') {
        LOG_W(TAG, "%s: warning: %s", s_id, msg);
    }
}

/* pda_memory while a Lua app runs (revision 46): its Lua heap. */
static void memory_hook(pda_memory_t *out)
{
    size_t total = s_heap.limit ? s_heap.limit : s_heap.size;
    size_t room = total > s_heap.used ? total - s_heap.used : 0;
    size_t largest = lh_largest_free(&s_heap);
    out->total = (uint32_t)total;
    out->used = (uint32_t)s_heap.used;
    out->peak = (uint32_t)s_heap.peak;
    out->largest = (uint32_t)(largest < room ? largest : room);
}

static void close_state(void)
{
    if (!s_L) {
        return;
    }
    lua_State *L = s_L;
    s_L = NULL;
    s_app_ref = LUA_NOREF;
    if (setjmp(s_jmp) == 0) {
        s_jmp_armed = true;
        watchdog_arm(L); /* __close handlers of open coroutines run here */
        lua_close(L);
    } else {
        LOG_E(TAG, "%s: abandoned the Lua state after a panic", s_id);
    }
    s_jmp_armed = false;
    s_armed = false;
    LOG_I(TAG, "%s: heap peak %u KB of %u KB", s_id, (unsigned)(s_heap.peak / 1024),
          (unsigned)(s_heap.size / 1024));
    pda_rt_set_memory_hook(NULL);
}

/* Stops the app: tells the user, frees everything, goes back to the launcher. */
static void die(const char *msg)
{
    if (s_dead) {
        return;
    }
    s_dead = true;
    LOG_E(TAG, "%s stopped: %s", s_id, msg);
    applog_crash(msg); /* revision 48: the whole traceback, on the card */
    if (s_stopping) {
        close_state();
        return; /* the app is leaving anyway */
    }
    char text[MSG_MAX + 1];
    /* The first line only: the traceback stays in the log. */
    size_t n = strcspn(msg, "\n");
    if (n > MSG_MAX) {
        n = MSG_MAX;
    }
    memcpy(text, msg, n);
    text[n] = '\0';
    close_state();
    if (s_error_hook) {
        s_error_hook(s_title, text);
    } else {
        char body[MSG_MAX + 64];
        snprintf(body, sizeof(body), "%s stopped because of an error:\n\n%s", s_title, text);
        ui_alert(UI_ALERT_ERROR, "App Error", body, "OK");
    }
    os_switch_app(os_home());
}

static int msgh(lua_State *L)
{
    const char *msg = lua_tostring(L, 1);
    if (!msg) {
        if (luaL_callmeta(L, 1, "__tostring") && lua_type(L, -1) == LUA_TSTRING) {
            return 1;
        }
        msg = lua_pushfstring(L, "(error object is a %s value)", luaL_typename(L, 1));
    }
    luaL_traceback(L, L, msg, 1);
    return 1;
}

static int s_depth; /* protected_run() calls under way */
/* An event or a redraw under way (budget_begin): the OS may call into the app many times
 * for it (each table cell, each gadget), and all of them share one watchdog budget. */
static int s_budget;
static bool s_budget_armed; /* the shared budget has started counting */

static void budget_begin(void)
{
    s_budget++;
}

static void budget_end(void)
{
    if (s_budget > 0 && --s_budget == 0) {
        s_budget_armed = false;
    }
}

/* Runs `fn(L)` protected, with the watchdog; false (and the app stopped) on error. */
static bool protected_run(lua_CFunction fn, void *arg)
{
    if (!s_L || s_dead) {
        return false;
    }
    if (s_depth > 0) {
        /* Already inside the app (a control drawn while Lua runs): an error unwinds to the
         * outer pcall. */
        lua_pushcfunction(s_L, fn);
        lua_pushlightuserdata(s_L, arg);
        lua_call(s_L, 1, 0);
        return true;
    }
    lua_State *L = s_L;
    int status;
    /* An error in a nested call (a table's cell drawn from pda.set) longjmps past that
     * draw's pda_rt_clip_end(): unwind to this level whatever happens. */
    int clip = pda_rt_clip_level();
    if (setjmp(s_jmp) == 0) {
        s_jmp_armed = true;
        int top = lua_gettop(L);
        lua_pushcfunction(L, msgh); /* light C functions: no allocation outside pcall */
        lua_pushcfunction(L, fn);
        lua_pushlightuserdata(L, arg);
        if (s_budget && s_budget_armed) {
            s_armed = true; /* the same event: keep counting from its first call */
        } else {
            watchdog_arm(L);
            s_budget_armed = s_budget > 0;
        }
        pda_rt_clip_begin();
        s_depth++;
        status = lua_pcall(L, 1, 0, top + 1);
        s_depth--;
        pda_rt_clip_unwind(clip);
        s_armed = false;
        if (status != LUA_OK) {
            const char *m = status == LUA_ERRMEM ? NULL : lua_tostring(L, -1);
            static char buf[MSG_MAX * 2];
            if (status == LUA_ERRMEM || !m) {
                snprintf(buf, sizeof(buf), "out of memory (%u KB app heap)",
                         (unsigned)(s_heap.size / 1024));
            } else {
                snprintf(buf, sizeof(buf), "%s", m);
            }
            lua_settop(L, top);
            s_jmp_armed = false;
            die(buf);
            return false;
        }
        lua_settop(L, top);
    } else {
        s_jmp_armed = false;
        s_depth = 0;
        pda_rt_clip_unwind(clip);
        s_L = NULL; /* do not touch a state that panicked; the arena is reset anyway */
        die("internal error in the Lua runtime");
        return false;
    }
    s_jmp_armed = false;
    return true;
}

/* ---- Sandbox --------------------------------------------------------------------------- */

static int l_print(lua_State *L)
{
    int n = lua_gettop(L); /* before luaL_buffinit, which may push a box */
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    for (int i = 1; i <= n; i++) {
        if (i > 1) {
            luaL_addchar(&b, '\t');
        }
        luaL_tolstring(L, i, NULL);
        luaL_addvalue(&b);
    }
    luaL_pushresult(&b);
    LOG_I(TAG, "%s: %s", s_id, lua_tostring(L, -1));
    return 0;
}

/* load(chunk [, name [, mode [, env]]]): text chunks only (a function as the chunk is not
 * supported). */
static int l_load(lua_State *L)
{
    size_t len;
    const char *s = luaL_checklstring(L, 1, &len);
    const char *name = luaL_optstring(L, 2, "=(load)");
    const char *mode = luaL_optstring(L, 3, "bt");
    int env = !lua_isnone(L, 4) ? 4 : 0;
    if (!strchr(mode, 't')) {
        luaL_pushfail(L);
        lua_pushliteral(L, "binary chunks are not allowed");
        return 2;
    }
    int st = luaL_loadbufferx(L, s, len, name, "t");
    if (st == LUA_OK) {
        if (env) {
            lua_pushvalue(L, env);
            if (!lua_setupvalue(L, -2, 1)) {
                lua_pop(L, 1);
            }
        }
        return 1;
    }
    luaL_pushfail(L);
    lua_insert(L, -2);
    return 2;
}

typedef struct {
    int fd;
    bool first;
    char buf[256];
} reader_t;

static const char *read_chunk(lua_State *L, void *ud, size_t *size)
{
    (void)L;
    reader_t *r = ud;
    int n = hal_fs_read(r->fd, r->buf, sizeof(r->buf));
    if (n <= 0) {
        *size = 0;
        return NULL;
    }
    const char *p = r->buf;
    if (r->first) {
        r->first = false;
        if (n >= 3 && memcmp(p, "\xEF\xBB\xBF", 3) == 0) { /* UTF-8 BOM */
            p += 3;
            n -= 3;
        }
    }
    *size = (size_t)n;
    return p;
}

/* Loads <package>/<rel> as a text chunk named "@<id>/<rel>". */
static int load_file(lua_State *L, const char *rel)
{
    static reader_t r; /* one load at a time */
    char path[HAL_FS_PATH_MAX], name[HAL_FS_PATH_MAX];
    if ((size_t)snprintf(path, sizeof(path), "%s/%s", s_dir, rel) >= sizeof(path)) {
        return luaL_error(L, "path too long: %s", rel);
    }
    snprintf(name, sizeof(name), "@%s/%.60s", s_id, rel);
    r.fd = hal_fs_open(path, HAL_FS_READ);
    if (r.fd < 0) {
        return luaL_error(L, "cannot open %s/%s", s_id, rel);
    }
    r.first = true;
    int st = lua_load(L, read_chunk, &r, name, "t");
    hal_fs_close(r.fd);
    if (st != LUA_OK) {
        return lua_error(L);
    }
    return 1;
}

/* require(name): <name>.lua from the package ("a.b" = a/b.lua), loaded once. */
static int l_require(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    size_t n = strlen(name);
    if (n == 0 || n > 48) {
        return luaL_error(L, "bad module name '%s'", name);
    }
    char rel[64];
    for (size_t i = 0; i <= n; i++) {
        char c = name[i];
        bool ok = c == '\0' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || (c == '.' && i > 0 && i + 1 < n);
        if (!ok) {
            return luaL_error(L, "bad module name '%s'", name);
        }
        rel[i] = c == '.' ? '/' : c;
    }
    lua_getfield(L, LUA_REGISTRYINDEX, "pda.loaded");
    lua_getfield(L, -1, name);
    if (!lua_isnil(L, -1)) {
        return 1;
    }
    lua_pop(L, 1);
    strcat(rel, ".lua");
    load_file(L, rel);
    lua_pushstring(L, name);
    lua_call(L, 1, 1);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_pushboolean(L, 1);
    }
    lua_pushvalue(L, -1);
    lua_setfield(L, -3, name);
    return 1;
}

static int l_os_time(lua_State *L)
{
    if (!lua_isnoneornil(L, 1)) {
        return luaL_error(L, "os.time with a table is not available; use pda.now()");
    }
    lua_pushinteger(L, (lua_Integer)hal_rtc_get()); /* UTC, like standard Lua */
    return 1;
}

static int l_os_clock(lua_State *L)
{
    lua_pushnumber(L, (lua_Number)hal_time_ms() / 1000.0);
    return 1;
}

/* setmetatable without finalizers. Lua runs __gc with debug hooks off, so the watchdog
 * could not stop one that loops; Lua only registers a finalizer when the metatable has
 * __gc at setmetatable time, and apps have no other way to set a metatable. */
static int l_setmetatable(lua_State *L)
{
    if (lua_type(L, 2) == LUA_TTABLE) {
        lua_pushliteral(L, "__gc");
        if (lua_rawget(L, 2) != LUA_TNIL) {
            return luaL_error(L, "__gc metamethods are not supported");
        }
        lua_pop(L, 1);
    }
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, 1);
    return 1;
}

static void open_sandbox(lua_State *L)
{
    static const luaL_Reg libs[] = {
        {LUA_GNAME, luaopen_base},       {LUA_COLIBNAME, luaopen_coroutine},
        {LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string},
        {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8},
    };
    for (size_t i = 0; i < sizeof(libs) / sizeof(libs[0]); i++) {
        luaL_requiref(L, libs[i].name, libs[i].func, 1);
        lua_pop(L, 1);
    }
    /* Base library: no files, no bytecode. */
    lua_pushnil(L);
    lua_setglobal(L, "dofile");
    lua_pushnil(L);
    lua_setglobal(L, "loadfile");
    lua_pushcfunction(L, l_load);
    lua_setglobal(L, "load");
    lua_pushcfunction(L, l_print);
    lua_setglobal(L, "print");
    lua_pushcfunction(L, l_require);
    lua_setglobal(L, "require");
    lua_getglobal(L, "setmetatable");
    lua_pushcclosure(L, l_setmetatable, 1);
    lua_setglobal(L, "setmetatable");
    lua_getglobal(L, LUA_STRLIBNAME);
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");
    lua_pop(L, 1);
    /* A small os table: the two calls portable code uses most. */
    lua_createtable(L, 0, 2);
    lua_pushcfunction(L, l_os_time);
    lua_setfield(L, -2, "time");
    lua_pushcfunction(L, l_os_clock);
    lua_setfield(L, -2, "clock");
    lua_setglobal(L, "os");
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "pda.loaded");
    luaopen_pda(L);
    lua_setglobal(L, "pda");
}

static int boot(lua_State *L)
{
    open_sandbox(L);
    load_file(L, "main.lua");
    lua_call(L, 0, 1);
    if (!lua_istable(L, -1)) {
        return luaL_error(L, "%s/main.lua must return the app table (got %s)", s_id,
                          luaL_typename(L, -1));
    }
    s_app_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    return 0;
}

/* ---- Callbacks ------------------------------------------------------------------------- */

typedef struct {
    const char *name;
    pda_event_t ev;
} call_t;


static int dispatch(lua_State *L)
{
    const call_t *c = lua_touserdata(L, 1);
    lua_rawgeti(L, LUA_REGISTRYINDEX, s_app_ref);
    lua_getfield(L, -1, c->name);
    if (lua_isnil(L, -1)) {
        return 0;
    }
    int n = 0;
    const pda_event_t *e = &c->ev;
    switch (e->type) {
    case PDA_EVT_DESCRIBE: /* describe(x, y) */
        lua_pushinteger(L, e->x);
        lua_pushinteger(L, e->y);
        n = 2;
        break;
    case PDA_EVT_PEN_DOWN:
    case PDA_EVT_PEN_MOVE:
    case PDA_EVT_PEN_UP:
        lua_pushinteger(L, e->x);
        lua_pushinteger(L, e->y);
        n = 2;
        if (e->id) { /* inside a gadget */
            lua_pushinteger(L, e->id);
            n = 3;
        }
        break;
    case PDA_EVT_KEY_DOWN:
    case PDA_EVT_KEY_UP:
        lua_pushstring(L, lpda_key_name(e->key));
        n = 1;
        break;
    case PDA_EVT_CHAR:
        if (e->key < 0x80) {
            char s[2] = {(char)e->key, 0};
            lua_pushstring(L, s);
        } else {
            lua_pushfstring(L, "%U", (long)e->key);
        }
        n = 1;
        break;
    case PDA_EVT_CONTROL:
        lua_pushinteger(L, e->id);
        lpda_push_control_value(L, e->id, e->value);
        n = 2 + lpda_push_control_extra(L, e->id, e->x, e->key);
        break;
    case PDA_EVT_MENU:
        lua_pushinteger(L, e->id);
        n = 1;
        break;
    case PDA_EVT_NET: /* fetched(id, answer) or net(id, what, error) */
        lua_pushinteger(L, e->id);
        n = 1 + lpda_push_net(L, e);
        break;
    case PDA_EVT_SORT: /* sort(id, column from 1, descending) */
        lua_pushinteger(L, e->id);
        lua_pushinteger(L, e->value + 1);
        lua_pushboolean(L, e->key != 0);
        n = 3;
        break;
    case PDA_EVT_ROW_MOVED: /* row_moved(id, from, to), from 1 */
        lua_pushinteger(L, e->id);
        lua_pushinteger(L, e->value + 1);
        lua_pushinteger(L, e->key + 1);
        n = 3;
        break;
    case PDA_EVT_ROW_MENU: /* row_menu(id, row, item, [column]), all from 1 */
        lua_pushinteger(L, e->id);
        lua_pushinteger(L, e->value + 1);
        lua_pushinteger(L, e->key + 1);
        n = 3;
        if (lpda_is_table(L, e->id)) {
            lua_pushinteger(L, e->x + 1);
            n = 4;
        }
        break;
    case PDA_EVT_MODULE: {
        static const char *const what[] = {"?", "ready", "removed", "int", "data"};
        lua_pushstring(L, e->id < 5 ? what[e->id] : "?");
        n = 1;
        break;
    }
    case PDA_EVT_MIC: /* mic(samples waiting), or mic(nil, why) when it stopped */
        if (e->value >= 0) {
            lua_pushinteger(L, e->value);
            n = 1;
        } else {
            lua_pushnil(L);
            lpda_push_mic_error(L, e->value);
            n = 2;
        }
        break;
    case PDA_EVT_FEATURE:
        lua_pushstring(L, part_name(e->id));
        lpda_push_here(L, e->value);
        n = 2;
        break;
    case PDA_EVT_REMINDER: /* reminder(slot) */
        lua_pushinteger(L, e->value);
        n = 1;
        break;
    case PDA_EVT_PLAYED: /* played(), or played(why) when it stopped */
        if (e->value < 0) {
            lpda_push_play_error(L, e->value);
            n = 1;
        }
        break;
    case PDA_EVT_BLE: /* ble(what, ...) */
        n = lpda_push_ble(L, e->key, e->value);
        if (n < 0) {
            return 0; /* nothing to say: no call */
        }
        break;
    case PDA_EVT_MEDIA: /* media(what, value) */
        n = lpda_push_media(L, e->key, e->value);
        if (n < 0) {
            return 0;
        }
        break;
    case PDA_EVT_RADIO: /* radio({state=true, ...}) */
        n = lpda_push_radio(L, e->key);
        break;
    case PDA_EVT_SPEECH: { /* speech(what, tag) */
        static const char *const what[] = {"", "now", "done", "stopped", "word"};
        lua_pushstring(L, e->key <= PDA_SPEECH_EV_WORD ? what[e->key] : "");
        lua_pushinteger(L, e->value);
        n = 2;
        break;
    }
    case PDA_EVT_FRAME: /* frame(dt, n) */
        lua_pushinteger(L, e->x);
        lua_pushinteger(L, e->value);
        n = 2;
        break;
    case PDA_EVT_TOAST: /* toast(id, used) */
        lua_pushinteger(L, e->id);
        lua_pushboolean(L, e->value != 0);
        n = 2;
        break;
    case PDA_EVT_SPOT: /* spot(place, cell), both from 1; nil: on a control */
        if (e->value >= 0) {
            lua_pushinteger(L, e->id + 1);
            lua_pushinteger(L, e->value + 1);
            n = 2;
        } else {
            lua_pushnil(L);
            n = 1;
        }
        break;
    default:
        break;
    }
    if (s_call_hook) {
        s_call_hook(L, c->name, n);
    }
    lua_call(L, n, 0);
    return 0;
}

bool lua_rt_callback(lua_CFunction fn, void *arg)
{
    return protected_run(fn, arg);
}

static bool call(const char *name, const pda_event_t *e)
{
    call_t c = {name, {0}};
    if (e) {
        c.ev = *e;
    }
    return protected_run(dispatch, &c);
}

static void redraw(void)
{
    if (s_L && !s_dead) {
        budget_begin(); /* the controls' draw functions and draw(): one budget */
        pda_form_draw();
        call("draw", NULL);
        budget_end();
    }
}

/* ---- Lifecycle ------------------------------------------------------------------------- */

static bool s_any_screen; /* the next start: manifest "screen": "any" */
static bool s_lent;       /* the arena lent to the voice (lua_rt_lend) */

void *lua_rt_lend(size_t *size)
{
    *size = 0;
    if (s_L || s_lent) {
        return NULL; /* a Lua app has it */
    }
    size_t sz;
    void *a = hal_lua_arena(&sz);
    if (sz < 4096u) {
        return NULL;
    }
    s_lent = true;
    *size = sz;
    return a;
}

void lua_rt_unlend(void)
{
    s_lent = false;
}

bool lua_rt_start_dir(const char *id, const char *title, const char *dir)
{
    bool any_screen = s_any_screen;
    s_any_screen = false;
    close_state();
    snprintf(s_id, sizeof(s_id), "%s", id);
    snprintf(s_title, sizeof(s_title), "%s", title);
    snprintf(s_dir, sizeof(s_dir), "%s", dir);
    s_dead = false;
    pda_rt_begin(id, any_screen);
    pda_rt_set_package_dir(dir);
    if (s_lent) {
        speech_reclaim(); /* the voice reading aloud gives the arena back */
    }
    size_t size;
    void *arena = hal_lua_arena(&size);
    if (size < 4096u) {
        /* The board's PSRAM failed (hal.h): the arena must not be touched. */
        die("no memory for apps (PSRAM not working)");
        return false;
    }
    lh_init(&s_heap, arena, size);
    pda_rt_set_memory_hook(memory_hook);
    s_L = lua_newstate(l_alloc, NULL);
    if (!s_L) {
        die("out of memory while starting");
        return false;
    }
    lua_atpanic(s_L, panic);
    lua_setwarnf(s_L, warn_fn, NULL);
    LOG_I(TAG, "starting %s (%u KB heap)", id, (unsigned)(size / 1024));
    if (!protected_run(boot, NULL) || !call("start", NULL)) {
        return false;
    }
    redraw();
    return !s_dead;
}

void lua_rt_start(void)
{
    const pkg_t *p = pkg_of(os_current_app());
    if (!p) {
        LOG_E(TAG, "no package for app '%s'", os_current_app() ? os_current_app()->name : "?");
        os_switch_app(os_home());
        return;
    }
    char dir[HAL_FS_PATH_MAX];
    pkg_dir(p->info.id, dir, sizeof(dir));
    s_any_screen = p->info.any_screen;
    lua_rt_start_dir(p->info.id, p->info.name, dir);
}

static void handle(const evt_t *e)
{
    pda_event_t pe;
    if (!pda_rt_translate(e, &pe)) {
        return;
    }
    switch (pe.type) {
    case PDA_EVT_PEN_DOWN:
        call("pen_down", &pe);
        break;
    case PDA_EVT_PEN_MOVE:
        call("pen_move", &pe);
        break;
    case PDA_EVT_PEN_UP:
        call("pen_up", &pe);
        break;
    case PDA_EVT_KEY_DOWN:
        call("key", &pe);
        break;
    case PDA_EVT_KEY_UP:
        call("key_up", &pe);
        break;
    case PDA_EVT_CHAR:
        call("char", &pe);
        break;
    case PDA_EVT_CONTROL:
        call("control", &pe);
        break;
    case PDA_EVT_ROW_MENU:
        call("row_menu", &pe);
        break;
    case PDA_EVT_ROW_MOVED:
        call("row_moved", &pe);
        break;
    case PDA_EVT_SORT:
        call("sort", &pe);
        break;
    case PDA_EVT_NET:
        if (pe.key == PDA_NET_DONE) {
            call("fetched", &pe);
            pda_http_close(pe.id); /* Lua has it all now */
        } else {
            call("net", &pe);
        }
        break;
    case PDA_EVT_MENU:
        call("menu", &pe);
        break;
    case PDA_EVT_TIMER:
        call("timer", &pe);
        break;
    case PDA_EVT_FRAME: /* revision 66: frame(dt, n) */
        call("frame", &pe);
        break;
    case PDA_EVT_MODULE:
        call("module", &pe);
        break;
    case PDA_EVT_FEATURE:
        call("feature", &pe);
        break;
    case PDA_EVT_MIC:
        call("mic", &pe);
        break;
    case PDA_EVT_REMINDER:
        call("reminder", &pe);
        break;
    case PDA_EVT_PLAYED:
        call("played", &pe);
        break;
    case PDA_EVT_BLE:
        call("ble", &pe);
        break;
    case PDA_EVT_MEDIA:
        call("media", &pe);
        break;
    case PDA_EVT_RADIO:
        call("radio", &pe);
        break;
    case PDA_EVT_SPEECH:
        call("speech", &pe);
        break;
    case PDA_EVT_DESCRIBE:
        call("describe", &pe);
        break;
    case PDA_EVT_TOAST:
        call("toast", &pe);
        break;
    case PDA_EVT_SPOT:
        call("spot", &pe);
        break;
    case PDA_EVT_REDRAW:
        redraw();
        break;
    default:
        break;
    }
}

void lua_rt_handle(const evt_t *e)
{
    if (!s_L || s_dead) {
        return;
    }
    /* A table scrolled by the OS (each cell drawn) and the app's handler: one budget. */
    budget_begin();
    handle(e);
    budget_end();
}

void lua_rt_stop(void)
{
    if (s_L && !s_dead) {
        s_stopping = true;
        call("stop", NULL); /* an error here is logged; everything is freed either way */
        s_stopping = false;
    }
    close_state();
    pda_rt_end();
}

void lua_rt_init(void)
{
    pkg_set_runtime(lua_rt_start, lua_rt_handle, lua_rt_stop);
}

void lua_rt_set_error_hook(void (*fn)(const char *title, const char *msg))
{
    s_error_hook = fn;
}

void lua_rt_set_limits(uint32_t step_limit, uint32_t time_ms)
{
    s_step_limit = step_limit ? step_limit : LUA_RT_STEP_LIMIT;
    s_time_limit = time_ms ? time_ms : LUA_RT_TIME_MS;
}

bool lua_rt_alive(void)
{
    return s_L != NULL && !s_dead;
}

size_t lua_rt_heap_peak(void)
{
    return s_heap.peak;
}

size_t lua_rt_heap_used(size_t *size)
{
    *size = s_heap.size;
    return s_heap.used;
}
