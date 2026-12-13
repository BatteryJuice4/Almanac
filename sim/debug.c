/*
 * debug.c — a debugger for Lua apps in the simulator (simlib.h, "Debugging Lua apps"):
 * breakpoints, stepping and pausing, through the Lua runtime's line hook
 * (lua_rt_set_line_hook; the device never sets one).
 *
 * When the app stops, the hook (on the OS thread, the only one that touches the Lua
 * state) takes a snapshot of the call stack and each frame's variables as text, hands it
 * to the host, and waits for simlib_debug(). Values are read raw (no metamethods), so
 * looking at them never runs app code.
 */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "lauxlib.h"
#include "lua.h"
#include "lua/lua_rt.h"
#include "lua/lua_rt_internal.h"
#include "sim.h"
#include "simlib.h"
#include "speed.h"

#define MAX_BREAKS 256
#define MAX_FRAMES 16
#define MAX_VARS   48
#define POOL_BYTES (64 * 1024)

typedef struct {
    char file[64];
    int line;
} brk_t;

typedef enum { MODE_RUN, MODE_STEP_IN, MODE_STEP_OVER, MODE_STEP_OUT } mode_t_;

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_cond = PTHREAD_COND_INITIALIZER;
static brk_t s_breaks[MAX_BREAKS];
static int s_nbreaks;
static mode_t_ s_mode;
static int s_step_depth;
static bool s_pause_req, s_released;
static int s_cmd = -1; /* simlib_debug_t while paused, -1 while waiting */
static const simlib_host_t *s_host;

static void line_hook(lua_State *L, lua_Debug *ar);

/* With s_lock held: the hook is on only while there is something to stop for, because it
 * costs time on every line the app runs. */
static void update_hook(void)
{
    bool want = s_host && s_host->paused && !s_released &&
                (s_nbreaks > 0 || s_mode != MODE_RUN || s_pause_req);
    lua_rt_set_line_hook(want ? line_hook : NULL);
}

/* ---- Breakpoints and commands (any thread) ---------------------------------------------- */

void simlib_break(const char *file, int line, bool on)
{
    if (!file || line < 1 || strlen(file) >= sizeof(s_breaks[0].file)) {
        return;
    }
    pthread_mutex_lock(&s_lock);
    int at = -1;
    for (int i = 0; i < s_nbreaks; i++) {
        if (s_breaks[i].line == line && !strcmp(s_breaks[i].file, file)) {
            at = i;
        }
    }
    if (on && at < 0 && s_nbreaks < MAX_BREAKS) {
        snprintf(s_breaks[s_nbreaks].file, sizeof(s_breaks[0].file), "%s", file);
        s_breaks[s_nbreaks++].line = line;
    } else if (!on && at >= 0) {
        s_breaks[at] = s_breaks[--s_nbreaks];
    }
    update_hook();
    pthread_mutex_unlock(&s_lock);
}

void simlib_break_clear(void)
{
    pthread_mutex_lock(&s_lock);
    s_nbreaks = 0;
    update_hook();
    pthread_mutex_unlock(&s_lock);
}

void simlib_debug(simlib_debug_t what)
{
    pthread_mutex_lock(&s_lock);
    if (what == SIMLIB_DEBUG_PAUSE) {
        s_pause_req = true;
        update_hook();
    } else {
        s_cmd = (int)what;
        pthread_cond_broadcast(&s_cond);
    }
    pthread_mutex_unlock(&s_lock);
    if (what == SIMLIB_DEBUG_PAUSE) {
        /* The app may be idle: the next event it gets runs a line and stops there. */
        hal_signal_event();
    }
}

/* ---- Snapshot (OS thread) --------------------------------------------------------------- */

static char s_pool[POOL_BYTES];
static size_t s_used;
static simlib_frame_t s_frames[MAX_FRAMES];
static simlib_var_t s_vars[MAX_FRAMES][MAX_VARS];

static const char *keep(const char *s)
{
    size_t n = strlen(s) + 1;
    if (s_used + n > sizeof(s_pool)) {
        return "…";
    }
    char *p = memcpy(s_pool + s_used, s, n);
    s_used += n;
    return p;
}

typedef struct {
    char *p;
    size_t left;
} out_t;

static void put(out_t *o, const char *s)
{
    size_t n = strlen(s);
    if (n >= o->left) {
        n = o->left ? o->left - 1 : 0;
    }
    memcpy(o->p, s, n);
    o->p += n;
    o->left -= n;
    if (o->left) {
        *o->p = '\0';
    }
}

static bool is_name(const char *s, size_t n)
{
    if (n == 0 || !((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z') || s[0] == '_')) {
        return false;
    }
    for (size_t i = 1; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

/* The value at idx as text, without running metamethods. Tables show one level. */
static void describe(lua_State *L, int idx, out_t *o, int depth)
{
    char tmp[64];
    idx = lua_absindex(L, idx);
    switch (lua_type(L, idx)) {
    case LUA_TNIL:
        put(o, "nil");
        break;
    case LUA_TBOOLEAN:
        put(o, lua_toboolean(L, idx) ? "true" : "false");
        break;
    case LUA_TNUMBER:
        if (lua_isinteger(L, idx)) {
            snprintf(tmp, sizeof(tmp), "%lld", (long long)lua_tointeger(L, idx));
        } else {
            snprintf(tmp, sizeof(tmp), "%.14g", (double)lua_tonumber(L, idx));
        }
        put(o, tmp);
        break;
    case LUA_TSTRING: {
        size_t n;
        const char *s = lua_tolstring(L, idx, &n);
        put(o, "\"");
        size_t shown = 0;
        for (size_t i = 0; i < n && shown < 60; i++, shown++) {
            char c[3] = {s[i], 0, 0};
            if (s[i] == '\n') {
                c[0] = '\\';
                c[1] = 'n';
            } else if (s[i] == '"' || s[i] == '\\') {
                c[0] = '\\';
                c[1] = s[i];
            } else if ((unsigned char)s[i] < 0x20) {
                c[0] = '?';
            }
            put(o, c);
        }
        put(o, n > 60 ? "\"…" : "\"");
        break;
    }
    case LUA_TTABLE: {
        if (depth > 0) {
            put(o, "{…}");
            break;
        }
        if (!lua_checkstack(L, 4)) {
            put(o, "{…}");
            break;
        }
        put(o, "{");
        int count = 0;
        lua_Integer next_index = 1; /* array part shown without keys */
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            if (count == 8) {
                put(o, ", …");
                lua_pop(L, 2);
                break;
            }
            if (count++) {
                put(o, ", ");
            }
            if (lua_isinteger(L, -2) && lua_tointeger(L, -2) == next_index) {
                next_index++;
            } else if (lua_type(L, -2) == LUA_TSTRING) {
                size_t n;
                const char *k = lua_tolstring(L, -2, &n);
                if (is_name(k, n)) {
                    put(o, k);
                } else {
                    put(o, "[");
                    describe(L, -2, o, 1);
                    put(o, "]");
                }
                put(o, " = ");
            } else {
                put(o, "[");
                describe(L, -2, o, 1);
                put(o, "] = ");
            }
            describe(L, -1, o, depth + 1);
            lua_pop(L, 1);
        }
        put(o, "}");
        break;
    }
    case LUA_TFUNCTION:
        put(o, lua_iscfunction(L, idx) ? "built-in function" : "function");
        break;
    case LUA_TTHREAD:
        put(o, "coroutine");
        break;
    default:
        put(o, lua_typename(L, lua_type(L, idx)));
    }
}

static const char *value_text(lua_State *L, int idx)
{
    char buf[512];
    out_t o = {buf, sizeof(buf)};
    buf[0] = '\0';
    describe(L, idx, &o, 0);
    return keep(buf);
}

static int stack_depth(lua_State *L)
{
    lua_Debug ar;
    int n = 0;
    while (lua_getstack(L, n, &ar)) {
        n++;
    }
    return n;
}

static int snapshot(lua_State *L)
{
    s_used = 0;
    int nf = 0;
    lua_Debug ar;
    for (int level = 0; nf < MAX_FRAMES && lua_getstack(L, level, &ar); level++) {
        if (!lua_getinfo(L, "nSlf", &ar)) {
            continue;
        }
        int fn = lua_gettop(L); /* the function, pushed by "f" */
        if (ar.what[0] == 'C') {
            lua_pop(L, 1);
            continue; /* the runtime and built-in functions: nothing to see */
        }
        simlib_frame_t *f = &s_frames[nf];
        char name[96];
        if (ar.what[0] == 'm') {
            snprintf(name, sizeof(name), "main chunk");
        } else if (ar.name) {
            snprintf(name, sizeof(name), "%s", ar.name);
        } else if (lua_rt_app_function_name(L, fn, name, sizeof(name))) {
            /* app.start and the other entry points */
        } else {
            snprintf(name, sizeof(name), "function at line %d", ar.linedefined);
        }
        f->function = keep(name);
        f->file = keep(ar.source[0] == '@' ? ar.source + 1 : ar.short_src);
        f->line = ar.currentline > 0 ? ar.currentline : 0;
        int nv = 0;
        for (int i = 1; nv < MAX_VARS; i++) {
            const char *vn = lua_getlocal(L, &ar, i);
            if (!vn) {
                break;
            }
            if (vn[0] != '(') { /* "(temporary)", "(for state)" */
                s_vars[nf][nv].name = keep(vn);
                s_vars[nf][nv].value = value_text(L, -1);
                s_vars[nf][nv].upvalue = false;
                nv++;
            }
            lua_pop(L, 1);
        }
        for (int i = 1; nv < MAX_VARS; i++) {
            const char *vn = lua_getupvalue(L, fn, i);
            if (!vn) {
                break;
            }
            if (strcmp(vn, "_ENV") && vn[0]) {
                s_vars[nf][nv].name = keep(vn);
                s_vars[nf][nv].value = value_text(L, -1);
                s_vars[nf][nv].upvalue = true;
                nv++;
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        f->vars = s_vars[nf];
        f->nvars = nv;
        nf++;
    }
    return nf;
}

/* ---- Moments: what was called, and the variables after it (OS thread) ------------------- */

#define MAX_MOMENT_VARS 200
#define MAX_SEEN        512
#define MAX_DEEP        8

static char s_calls[1024];       /* since the last moment */
static char s_last_call[32];     /* the latest one's name, */
static size_t s_last_at;         /* where it starts in s_calls */
static int s_last_times;         /* and how often in a row */
static simlib_var_t s_mvars[MAX_MOMENT_VARS];
static int s_nmvars;
static const void *s_seen[MAX_SEEN]; /* functions, tables and variables already looked at */
static int s_nseen;

static void call_hook(lua_State *L, const char *name, int nargs)
{
    speed_exclude_begin();
    size_t used = strlen(s_calls);
    if (!strcmp(name, s_last_call)) {
        used = s_last_at; /* the same again: in its place */
        s_last_times++;
    } else {
        s_last_times = 1;
        snprintf(s_last_call, sizeof(s_last_call), "%s", name);
    }
    out_t o = {s_calls + used, sizeof(s_calls) - used};
    s_last_at = used;
    if (used && s_last_times == 1) {
        put(&o, ", ");
        s_last_at += 2;
    }
    put(&o, "app.");
    put(&o, name);
    put(&o, "(");
    int top = lua_gettop(L);
    for (int i = top - nargs + 1; i <= top; i++) {
        if (i > top - nargs + 1) {
            put(&o, ", ");
        }
        describe(L, i, &o, 0);
    }
    put(&o, ")");
    if (s_last_times > 1) {
        char t[16];
        snprintf(t, sizeof(t), " x%d", s_last_times);
        put(&o, t);
    }
    speed_exclude_end();
}

static bool seen(const void *p)
{
    for (int i = 0; i < s_nseen; i++) {
        if (s_seen[i] == p) {
            return true;
        }
    }
    if (s_nseen < MAX_SEEN) {
        s_seen[s_nseen++] = p;
        return false;
    }
    return true; /* too many: no further */
}

static void add_var(lua_State *L, const char *prefix, const char *name, bool upvalue)
{
    if (s_nmvars == MAX_MOMENT_VARS) {
        return;
    }
    char full[96];
    snprintf(full, sizeof(full), "%s%s", prefix, name);
    s_mvars[s_nmvars++] = (simlib_var_t){keep(full), value_text(L, -1), upvalue};
}

/* Whether the table at the top has functions in it: a module (or the app table), whose
 * functions are followed instead of showing it. */
static bool has_functions(lua_State *L)
{
    bool found = false;
    int n = 0;
    lua_pushnil(L);
    while (lua_next(L, -2)) {
        bool f = lua_isfunction(L, -1);
        lua_pop(L, 1);
        if (f || ++n == 64) {
            found = f;
            lua_pop(L, 1);
            break;
        }
    }
    return found;
}

/* The value at the top: a function's shared variables, a module's functions. */
static void follow(lua_State *L, int deep)
{
    if (deep > MAX_DEEP || !lua_checkstack(L, 6) || lua_iscfunction(L, -1) || seen(lua_topointer(L, -1))) {
        return;
    }
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            if (lua_isfunction(L, -1)) {
                follow(L, deep + 1);
            }
            lua_pop(L, 1);
        }
        return;
    }
    const char *vn;
    for (int i = 1; (vn = lua_getupvalue(L, -1, i)) != NULL; i++) {
        if (strcmp(vn, "_ENV") && vn[0] && !seen(lua_upvalueid(L, -2, i))) {
            if (lua_isfunction(L, -1) || (lua_istable(L, -1) && has_functions(L))) {
                follow(L, deep + 1);
            } else {
                add_var(L, "", vn, true);
            }
        }
        lua_pop(L, 1);
    }
}

static int by_name(const void *a, const void *b)
{
    return strcmp(((const simlib_var_t *)a)->name, ((const simlib_var_t *)b)->name);
}

void sim_moment_watch(bool on);
bool sim_moment_take(simlib_moment_t *m);

void sim_moment_watch(bool on)
{
    s_calls[0] = s_last_call[0] = '\0';
    lua_rt_set_call_hook(on ? call_hook : NULL);
}

bool sim_moment_take(simlib_moment_t *m)
{
    if (!s_calls[0]) {
        return false;
    }
    static char calls[sizeof(s_calls)];
    memcpy(calls, s_calls, sizeof(calls));
    s_calls[0] = s_last_call[0] = '\0';
    speed_exclude_begin();
    s_used = 0;
    s_nmvars = s_nseen = 0;
    lua_State *L = lua_rt_look();
    if (L) {
        follow(L, 0); /* the app table's functions, then what else it holds */
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            if (lua_type(L, -2) == LUA_TSTRING && !lua_isfunction(L, -1)) {
                add_var(L, "app.", lua_tostring(L, -2), false);
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        lua_getfield(L, LUA_REGISTRYINDEX, LUA_LOADED_TABLE);
        lua_rawgeti(L, LUA_REGISTRYINDEX, LUA_RIDX_GLOBALS);
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            if (lua_type(L, -2) == LUA_TSTRING && !lua_isfunction(L, -1)) {
                const char *k = lua_tostring(L, -2);
                lua_pushvalue(L, -2);
                bool lib = lua_rawget(L, -5) != LUA_TNIL; /* string, math... */
                lua_pop(L, 1);
                if (!lib && k[0] != '_' && strcmp(k, "pda") && strcmp(k, "os")) {
                    add_var(L, "", k, false);
                }
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 2);
    }
    qsort(s_mvars, (size_t)s_nmvars, sizeof(s_mvars[0]), by_name);
    *m = (simlib_moment_t){lua_rt_app_id(), calls, s_nmvars, s_mvars};
    speed_exclude_end();
    return true;
}

/* ---- The hook (OS thread) --------------------------------------------------------------- */

static bool has_break(const char *file, int line)
{
    for (int i = 0; i < s_nbreaks; i++) {
        if (s_breaks[i].line == line && !strcmp(s_breaks[i].file, file)) {
            return true;
        }
    }
    return false;
}

static void line_hook(lua_State *L, lua_Debug *ar)
{
    /* Most lines have nothing to stop for: find that out from the line number alone (Lua
     * gives it), as asking for the file and the stack's depth takes many times longer. */
    pthread_mutex_lock(&s_lock);
    bool look = s_mode != MODE_RUN || s_pause_req;
    for (int i = 0; i < s_nbreaks && !look; i++) {
        look = s_breaks[i].line == ar->currentline;
    }
    look = look && !s_released;
    pthread_mutex_unlock(&s_lock);
    if (!look || !lua_getinfo(L, "Sl", ar) || ar->source[0] != '@') {
        return;
    }
    const char *file = ar->source + 1;
    int depth = stack_depth(L);
    const char *reason = NULL;
    pthread_mutex_lock(&s_lock);
    if (s_pause_req) {
        reason = "pause";
    } else if (s_mode == MODE_STEP_IN || (s_mode == MODE_STEP_OVER && depth <= s_step_depth) ||
               (s_mode == MODE_STEP_OUT && depth < s_step_depth)) {
        reason = "step";
    } else if (has_break(file, ar->currentline)) {
        reason = "breakpoint";
    }
    pthread_mutex_unlock(&s_lock);
    if (!reason) {
        return;
    }

    lua_rt_watchdog_pause(); /* the time stopped here doesn't count */
    speed_exclude_begin();   /* and the debugger's work is not the app's */
    simlib_stop_t stop = {reason, snapshot(L), s_frames};
    pthread_mutex_lock(&s_lock);
    s_pause_req = false;
    s_cmd = -1;
    pthread_mutex_unlock(&s_lock);
    s_host->paused(s_host->ctx, &stop);

    pthread_mutex_lock(&s_lock);
    while (s_cmd < 0 && !s_released) {
        pthread_cond_wait(&s_cond, &s_lock);
    }
    int cmd = s_released ? SIMLIB_DEBUG_CONTINUE : s_cmd;
    s_mode = cmd == SIMLIB_DEBUG_STEP_IN    ? MODE_STEP_IN
             : cmd == SIMLIB_DEBUG_STEP_OVER ? MODE_STEP_OVER
             : cmd == SIMLIB_DEBUG_STEP_OUT  ? MODE_STEP_OUT
                                             : MODE_RUN;
    s_step_depth = depth;
    s_cmd = -1;
    update_hook();
    pthread_mutex_unlock(&s_lock);
    speed_exclude_end();
    lua_rt_watchdog_resume();
}

void sim_debug_attach(const simlib_host_t *host);
void sim_debug_release(void);
void sim_debug_detach(void);
void sim_debug_reset(void);

/* ---- simlib.c's side -------------------------------------------------------------------- */

void sim_debug_attach(const simlib_host_t *host)
{
    pthread_mutex_lock(&s_lock);
    s_host = host;
    /* s_released is left alone: a quit sent before the run got here still stands (it
     * was cleared when the last run ended, sim_debug_reset). */
    s_mode = MODE_RUN;
    s_pause_req = false;
    s_cmd = -1;
    update_hook();
    pthread_mutex_unlock(&s_lock);
}

void sim_debug_release(void)
{
    pthread_mutex_lock(&s_lock);
    s_released = true;
    s_mode = MODE_RUN;
    s_pause_req = false;
    pthread_cond_broadcast(&s_cond);
    pthread_mutex_unlock(&s_lock);
}

void sim_debug_detach(void)
{
    sim_debug_release();
    pthread_mutex_lock(&s_lock);
    s_host = NULL;
    update_hook();
    pthread_mutex_unlock(&s_lock);
}

void sim_debug_reset(void)
{
    pthread_mutex_lock(&s_lock);
    s_released = false; /* the next run's breakpoints work, until its own quit */
    pthread_mutex_unlock(&s_lock);
}
