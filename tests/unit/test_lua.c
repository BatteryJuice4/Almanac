/*
 * test_lua.c — the Lua app runtime and sandbox: apps that misbehave in every way we could
 * think of must be stopped with a clear message, leave the OS working, and leave nothing
 * behind for the next app.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lua/lua_rt.h"
#include "ui/theme.h"
#include "os/fs.h"
#include "os/notify.h"
#include "os/pkg.h"
#include "test.h"
#include "test_data.h"

#define DIR "/sd/PDA/dev/t.pda" /* run directly, outside PDA/apps */

static char g_err[256];
static uint8_t *g_stack;
static size_t g_stack_size;

static size_t stack_used(void)
{
    size_t untouched = 0;
    while (g_stack && untouched < g_stack_size && g_stack[untouched] == 0xA5) {
        untouched++;
    }
    return g_stack_size - untouched;
}
static int g_errors;

static void on_error(const char *title, const char *msg)
{
    (void)title;
    snprintf(g_err, sizeof(g_err), "%s", msg);
    g_errors++;
}

/* Writes main.lua and starts it. True if the app is running afterwards. */
static bool run(const char *src)
{
    g_err[0] = '\0';
    fs_write_file(DIR "/main.lua", src, (int)strlen(src));
    bool ok = lua_rt_start_dir("t", "Test", DIR);
    if (getenv("STACK_TRACE")) {
        fprintf(stderr, "  stack %zu after: %.50s\n", stack_used(), src);
    }
    if (!ok) {
        fprintf(stderr, "  (app stopped: %.120s)\n", g_err);
    }
    return ok;
}

static bool err_has(const char *s)
{
    if (!strstr(g_err, s)) {
        fprintf(stderr, "  error was: \"%s\", expected \"%s\"\n", g_err, s);
        return false;
    }
    return true;
}

static void put(const char *path, const char *text)
{
    char dir[128];
    snprintf(dir, sizeof(dir), "%s", path);
    *strrchr(dir, '/') = '\0';
    fs_mkdirs(dir);
    fs_write_file(path, text, (int)strlen(text));
}

static void pen(evt_type_t type, int x, int y)
{
    evt_t e = {.type = type};
    e.pen.x = (int16_t)x;
    e.pen.y = (int16_t)y;
    lua_rt_handle(&e);
}

/* The app sets OK = true in a global and the test reads it back through a file. */
static const char *read_out(void)
{
    static char buf[256];
    int n = fs_read_file("/sd/PDA/appdata/t/out.txt", buf, sizeof(buf) - 1);
    buf[n > 0 ? n : 0] = '\0';
    return buf;
}

static int tests(void)
{
    fs_mkdirs(DIR);
    lua_rt_set_error_hook(on_error);
    lua_rt_set_limits(2000000, 0); /* fast watchdog: time does not pass in this test */

    /* A well-behaved app: starts, draws, handles the pen, stops. */
    CHECK(run("local n = 0\n"
              "return { start = function() pda.title('T') end,\n"
              "  pen_down = function(x, y) n = n + x + y end,\n"
              "  stop = function() pda.write('out.txt', tostring(n)) end }"));
    pen(EVT_PEN_DOWN, 10, 20);
    pen(EVT_PEN_DOWN, 300, 300); /* below the app area: not for the app */
    lua_rt_stop();
    CHECK(!strcmp(read_out(), "30"));
    CHECK_EQ(g_errors, 0);

    /* Errors at every stage stop the app with the message. */
    CHECK(!run("error('in chunk')"));
    CHECK(err_has("in chunk"));
    CHECK(!run("return 42"));
    CHECK(err_has("must return the app table"));
    CHECK(!run("return { start = function() error('in start') end }"));
    CHECK(err_has("t/main.lua:1: in start"));
    CHECK(!run("return {"));
    CHECK(err_has("expected"));
    CHECK(!run("return { start = function() error({}) end }"));
    CHECK(err_has("error object is a table"));
    CHECK(run("return { pen_up = function() local t; t.x = 1 end }"));
    pen(EVT_PEN_UP, 1, 1);
    CHECK(!lua_rt_alive());
    CHECK(err_has("attempt to index a nil value"));
    lua_rt_stop(); /* after a crash: harmless */

    /* An error in stop() is logged only: the user is already leaving. */
    int before = g_errors;
    /* Revision 1: pda.screen(). An app without "screen": "any" gets 240 x 240. */
    CHECK(run("local s = pda.screen()\n"
              "assert(s.width == 240 and s.height == 240 and pda.API_REVISION >= 1)\n"
              "assert(s.pitch_um == 147 and s.color == true)\n"
              "return {}"));
    /* Revision 17: the body font, "large" with Large text on. */
    CHECK(run("assert(pda.body_font() == 'std' and pda.API_REVISION >= 17)\n"
              "return {}"));
    ui_text_set_large(true);
    CHECK(run("assert(pda.body_font() == 'large')\nreturn {}"));
    ui_text_set_large(false);
    /* Revision 18: a notification in the system's list; an empty title is an error. */
    int notes = notify_count();
    CHECK(run("pda.notify('Timer', 'Tea is ready')\n"
              "assert(not pcall(pda.notify, ''))\nreturn {}"));
    CHECK_EQ(notify_count(), notes + 1);
    CHECK(!strcmp(notify_get(0)->title, "Timer") && !strcmp(notify_get(0)->text, "Tea is ready"));
    /* Revision 14: the clipboard, shared with every field's Copy and Paste. */
    CHECK(run("pda.clipboard('two\\nlines')\n"
              "assert(pda.clipboard() == 'two\\nlines' and pda.API_REVISION >= 14)\n"
              "pda.clipboard('')\n"
              "assert(pda.clipboard() == '')\n"
              "return {}"));
    CHECK(run("return { stop = function() error('late') end }"));
    lua_rt_stop();
    CHECK_EQ(g_errors, before);

    /* Runaway code. */
    CHECK(!run("return { start = function() while true do end end }"));
    CHECK(err_has("not responding"));
    CHECK(!run("return { start = function()\n"
               "  while true do pcall(function() while true do end end) end end }"));
    CHECK(err_has("not responding")); /* catching the watchdog error does not help */
    CHECK(!run("return { start = function()\n"
               "  local co = coroutine.wrap(function() while true do end end) co() end }"));
    CHECK(err_has("not responding"));
    /* Runaways that never jump back: recursion (as a tail call, which takes no stack), and
     * an iterator written in C. A coroutine's caller is stopped too. */
    CHECK(!run("local function f() return f() end\nreturn { start = f }"));
    CHECK(err_has("not responding"));
    CHECK(!run("local function f(n) if n > 0 then f(n - 1) f(n - 1) end end\n"
               "return { start = function() f(60) end }"));
    CHECK(err_has("not responding"));
    CHECK(!run("return { start = function() for _ in string.len, 'abc' do end end }"));
    CHECK(err_has("not responding"));
    CHECK(!run("return { start = function()\n"
               "  while true do\n"
               "    pcall(coroutine.wrap(function() while true do end end))\n"
               "  end end }"));
    CHECK(err_has("not responding"));
    CHECK(!run("return { start = function() while true do pcall(error) end end }"));
    CHECK(err_has("not responding"));
    /* The cells drawn for one redraw share one budget: each slow cell is under the limit,
     * but two together are not (2026-11-30; before, each cell got a fresh one). */
#define SLOW_TABLE(rows)                                                                           \
    "return { start = function()\n"                                                                \
    "  pda.table{id = 1, x = 0, y = 20, w = 100, h = 40, rows = " rows ", cols = 1,\n"             \
    "    row_h = 15, cell = function() for i = 1, 1200000 do end end}\n"                           \
    "end }"
    CHECK(run(SLOW_TABLE("1")));
    lua_rt_stop();
    CHECK(!run(SLOW_TABLE("2")));
    CHECK(err_has("not responding"));
#undef SLOW_TABLE
    CHECK(!run("return { start = function() string.rep('ab', 1 << 40) end }"));
    CHECK(err_has("too large") || err_has("out of memory"));

    /* 256 controls at once (revision 12); the 257th is refused. */
    CHECK(run("return { start = function()\n"
              "  for i = 1, 256 do pda.label{id = i, x = 0, y = 20, text = 'x'} end end }"));
    lua_rt_stop();
    CHECK(!run("return { start = function()\n"
               "  for i = 1, 257 do pda.label{id = i, x = 0, y = 20, text = 'x'} end end }"));
    CHECK(err_has("at most 256"));
    lua_rt_stop();

    /* Revision 13's styles: what each kind takes, and the mixes it refuses. */
    CHECK(
        run("return { start = function()\n"
            "  pda.slider{id = 1, x = 0, y = 20, w = 90, max = 5, style = 'hearts'}\n"
            "  pda.slider{id = 2, x = 0, y = 40, w = 90, max = 5, style = 'dots'}\n"
            "  pda.stepper{id = 3, x = 0, y = 60, w = 90, h = 20, style = 'pages'}\n"
            "  pda.scrollbar{id = 4, x = 0, y = 80, h = 30, max = 9, style = 'arrows'}\n"
            "  pda.list{id = 5, x = 0, y = 110, w = 90, h = 40, items = {'mail\\tIn'},\n"
            "           style = 'icons columns'}\n"
            "  pda.field{id = 6, x = 0, y = 150, w = 90, h = 40, text = 'x', style = 'view'}\n"
            "  pda.label{id = 7, x = 0, y = 190, w = 40, text = 'abcdefghijkl', style = 'middle'}\n"
            "  pda.tabs{id = 8, x = 0, y = 0, w = 90, items = {'A', 'B'}, style = 'bottom'}\n"
            "  pda.popup{id = 9, x = 100, y = 20, w = 60, items = {'A'}, style = 'button'}\n"
            "  pda.progress{id = 10, x = 100, y = 40, w = 20, h = 60, style = 'meter'}\n"
            "end }"));
    CHECK(pda_ctl_set_style(1, 0x10) == PDA_E_INVAL); /* hearts need stars */
    CHECK(pda_ctl_set_style(1, 0x38) == PDA_E_INVAL); /* hearts and dots */
    CHECK(pda_ctl_set_style(5, 0x28) == PDA_E_INVAL); /* icons in a grid */
    CHECK(pda_ctl_set_style(3, PDA_STYLE_STEPPER_PAGES + 1) == PDA_E_INVAL);
    CHECK(pda_ctl_set_style(10, PDA_STYLE_PROGRESS_BUSY) == PDA_OK);
    lua_rt_stop();
    CHECK(!run("return { start = function()\n"
               "  pda.stepper{id = 1, x = 0, y = 20, style = 'meter'} end }"));
    CHECK(err_has("unknown style"));
    lua_rt_stop();

    /* Revision 25: several rows chosen, trees, path bars, column titles, hints. */
    CHECK(run("return { start = function()\n"
              "  pda.list{id = 1, x = 0, y = 20, w = 90, h = 60, items = {'a', 'b', 'c'},\n"
              "           style = 'multi'}\n"
              "  pda.list{id = 2, x = 100, y = 20, w = 90, h = 60, items = {'folder\\tA'},\n"
              "           style = 'tree'}\n"
              "  pda.tabs{id = 3, x = 0, y = 0, w = 90, items = {'Card', 'PDA'}, style = 'path'}\n"
              "  pda.table{id = 4, x = 0, y = 90, w = 120, h = 60, rows = 3, cols = 2,\n"
              "            heads = {'Name'}, sort = 2, desc = true}\n"
              "  pda.field{id = 5, x = 0, y = 160, w = 90, hint = 'Name'}\n"
              "  assert(#pda.checked(1) == 0)\n"
              "  pda.checked(1, true)\n"
              "  local c = pda.checked(1)\n"
              "  assert(#c == 3 and c[1] == 1 and c[3] == 3)\n"
              "  pda.checked(1, 2, false)\n"
              "  c = pda.checked(1)\n"
              "  assert(#c == 2 and c[2] == 3)\n"
              "  local col, desc = pda.sort(4)\n"
              "  assert(col == 2 and desc == true)\n"
              "  pda.sort(4, nil)\n"
              "  assert(pda.sort(4) == nil)\n"
              "  pda.heads(4, {'A', 'B'})\n"
              "  pda.hint(5, nil)\n"
              "end }"));
    CHECK(pda_ctl_get_checked(1, -1) == 2);
    CHECK(pda_ctl_set_style(1, PDA_STYLE_LIST_MULTI | PDA_STYLE_LIST_CHECKS) == PDA_E_INVAL);
    CHECK(pda_ctl_set_style(1, PDA_STYLE_LIST_MULTI | PDA_STYLE_LIST_REORDER) == PDA_E_INVAL);
    CHECK(pda_ctl_set_style(1, PDA_STYLE_LIST_MULTI | PDA_STYLE_LIST_OUTLINE) == PDA_E_INVAL);
    CHECK(pda_ctl_set_style(2, PDA_STYLE_LIST_ICONS | PDA_STYLE_LIST_GRID) == PDA_E_INVAL);
    CHECK(pda_ctl_set_style(3, PDA_STYLE_TABS_PATH + 1) == PDA_E_INVAL);
    CHECK(pda_ctl_set_sort(4, 2, false) == PDA_E_INVAL); /* two columns: 0 and 1 */
    CHECK(pda_ctl_set_sort(1, 0, false) == PDA_E_INVAL); /* not a table */
    CHECK(pda_ctl_set_hint(4, "x") == PDA_E_INVAL);      /* not a field */
    lua_rt_stop();

    /* Revision 34: word suggestions off for a field. */
    CHECK(run("return { start = function()\n"
              "  pda.field{id = 1, x = 0, y = 20, w = 90, words = false}\n"
              "  pda.field{id = 2, x = 0, y = 40, w = 90}\n"
              "  pda.label{id = 3, x = 0, y = 60, text = 'x'}\n"
              "  pda.words(2, false)\n"
              "  pda.words(2, true)\n"
              "end }"));
    CHECK(pda_ctl_set_words(1, true) == PDA_OK);
    CHECK(pda_ctl_set_words(3, false) == PDA_E_INVAL); /* not a field */
    CHECK(pda_ctl_set_words(9, false) == PDA_E_INVAL); /* no such control */
    lua_rt_stop();
    CHECK(!run("return { start = function()\n"
               "  pda.field{id = 1, x = 0, y = 20, w = 90}\n"
               "  pda.words(1, 'no')\n"
               "end }"));
    lua_rt_stop();

    /* Revision 26: durations, countdowns, week strips. */
    CHECK(run("return { start = function()\n"
              "  pda.duration{id = 1, x = 0, y = 20, secs = 150}\n"
              "  assert(pda.get(1) == 120)\n" /* whole minutes */
              "  pda.duration{id = 2, x = 0, y = 40, secs = 150, style = 'seconds'}\n"
              "  assert(pda.get(2) == 150)\n"
              "  pda.set(2, 359999)\n" /* over check_int's 100000 */
              "  assert(pda.get(2) == 359999)\n"
              "  pda.countdown{id = 3, x = 0, y = 60, secs = 90, style = 'digits'}\n"
              "  assert(pda.get(3) == 90 and not pda.running(3))\n"
              "  pda.run(3, true)\n"
              "  assert(pda.running(3))\n"
              "  pda.set(3, 0)\n"
              "  assert(not pda.running(3))\n" /* nothing left: stopped */
              "  pda.run(3)\n"
              "  assert(not pda.running(3))\n"
              "  pda.countdown{id = 4, x = 0, y = 80, style = 'up', run = true}\n"
              "  assert(pda.running(4) and pda.get(4) == 0)\n"
              "  pda.month{id = 5, x = 0, y = 100, w = 230, h = 46, style = 'week',\n"
              "            year = 2026, month = 12, day = 9}\n"
              "  pda.checked(5, 7, true)\n"
              "  assert(pda.checked(5, 7))\n"
              "end }"));
    CHECK(pda_ctl_get_value(1) == 120);
    CHECK(pda_ctl_set_value(1, PDA_DURATION_MAX + 1) == PDA_E_INVAL);
    CHECK(pda_ctl_set_value(3, -1) == PDA_E_INVAL);
    CHECK(pda_ctl_set_running(1, true) == PDA_E_INVAL); /* not a countdown */
    CHECK(pda_ctl_get_running(4) == 1);
    CHECK(pda_ctl_set_checked(5, 7, true) == PDA_E_INVAL); /* a week has 0..6 */
    CHECK(pda_ctl_set_style(3, 4) == PDA_E_INVAL);
    CHECK(pda_ctl_set_style(5, PDA_STYLE_MONTH_WEEK + 1) == PDA_E_INVAL);
    lua_rt_stop();
    CHECK(!run("return { start = function()\n"
               "  pda.countdown{id = 1, x = 0, y = 20, secs = 400000} end }"));
    CHECK(err_has("secs must be"));
    lua_rt_stop();

    /* Revision 27: two sides. The test screen is 240 wide: one side at a time. */
    CHECK(run("return { start = function()\n"
              "  pda.split{id = 1, y = 18}\n"
              "  assert(pda.get(1) == 1)\n"
              "  local w, h = pda.side_size(1, 2)\n"
              "  pda.list{id = 2, split = 1, side = 1, x = 0, y = 0, w = 400, h = 400}\n"
              "  pda.label{id = 3, split = 1, side = 2, x = 4, y = 2, text = 'Hi'}\n"
              "  pda.set(1, 2)\n"
              "  assert(pda.get(1) == 2)\n"
              "end }"));
    {
        int w = 0, h = 0;
        CHECK(pda_ctl_get_side(1, 0, &w, &h) == PDA_OK && w > 200 && h > 100);
        int w2 = 0, h2 = 0;
        CHECK(pda_ctl_get_side(1, 1, &w2, &h2) == PDA_OK && w2 == w && h2 < h); /* Back */
        CHECK(pda_ctl_get_side(1, 2, &w, &h) == PDA_E_INVAL);
        CHECK(pda_ctl_set_side(1, 1, 0, 0, 0) == PDA_E_INVAL); /* not in itself */
        CHECK(pda_ctl_set_side(3, 2, 0, 0, 0) == PDA_E_INVAL); /* 2 is a list */
        CHECK(pda_ctl_set_value(1, 2) == PDA_E_INVAL);
        CHECK(pda_ctl_set_style(1, PDA_STYLE_SPLIT_BOTH) == PDA_OK);
        CHECK(pda_ctl_get_value(1) == 2); /* side by side */
        CHECK(pda_ctl_get_side(1, 0, &w, &h) == PDA_OK && w == 119); /* the details keep 120 */
        CHECK(pda_ctl_set_style(1, PDA_STYLE_SPLIT_BOTH + 1) == PDA_E_INVAL);
    }
    lua_rt_stop();

    /* Memory and stack exhaustion. */
    CHECK(!run("local t = {} for i = 1, 1e9 do t[i] = ('x'):rep(100) .. i end"));
    CHECK(err_has("out of memory"));
    CHECK(!run("local function f() return 1 + f() end f()"));
    CHECK(err_has("stack overflow"));
    CHECK(!run("local function f() coroutine.wrap(f)() end f()")); /* C stack */
    CHECK(!run("local s = ('('):rep(500) .. ('x'):rep(1) .. (')'):rep(500)\n"
               "assert(load('return ' .. s))"));
    CHECK(err_has("overflow") || err_has("too many"));
    CHECK(run("local function f() pcall(f) end f() return {}")); /* caught at each level */
    CHECK(!run("local function f(s) return (s:gsub('.', f)) end f('ab')")); /* biggest frames */
    CHECK(err_has("overflow"));
    CHECK(!run("local function f() table.sort({1, 2, 3}, function() return f() end) end f()"));
    CHECK(err_has("overflow"));
    CHECK(!run("local t = setmetatable({}, {__index = function(t, k) return t[k] end})\n"
               "return t.x"));
    CHECK(err_has("overflow"));

    /* After all that the arena still works and a new app gets all of it. */
    CHECK(run("return {}"));
    lua_rt_stop();
    CHECK(lua_rt_heap_peak() < 64 * 1024);

    /* The sandbox: no files, no OS, no debug, no bytecode. */
    CHECK(run("assert(io == nil and debug == nil and package == nil)\n"
              "assert(dofile == nil and loadfile == nil and string.dump == nil)\n"
              "assert(os.execute == nil and os.remove == nil and os.getenv == nil)\n"
              "assert(type(os.time()) == 'number' and type(os.clock()) == 'number')\n"
              "assert(load('\\27Lua') == nil)\n"
              "assert(load('return 1 + 1')() == 2)\n"
              "local env = {} ; load('x = 5', 'c', 't', env)() ; assert(env.x == 5 and x == nil)\n"
              "assert(load('x = 1', 'c', 'b') == nil)\n"
              "assert(collectgarbage('count') > 0)\n"
              "pda.write('out.txt', 'sandbox ok')\n"
              "return {}"));
    CHECK(!strcmp(read_out(), "sandbox ok"));
    lua_rt_stop();

    /* require: package modules only, loaded once, no path tricks. */
    fs_mkdirs(DIR "/lib");
    put(DIR "/lib/m.lua", "N = (N or 0) + 1 return { v = 7 }");
    CHECK(run("local m = require('lib.m') ; local m2 = require('lib.m')\n"
              "assert(m.v == 7 and m == m2 and N == 1)\n"
              "for _, bad in ipairs{'../x', 'lib/m', '', '.m', 'm.', 'a..b'} do\n"
              "  assert(not pcall(require, bad), bad) end\n"
              "assert(not pcall(require, 'missing'))\n"
              "return {}"));
    CHECK(lua_rt_alive());
    lua_rt_stop();

    /* Files: the app's own folder only. */
    CHECK(run("pda.delete('out.txt')\n"
              "assert(pda.write('a.txt', 'hello'))\n"
              "assert(pda.read('a.txt') == 'hello')\n"
              "assert(pda.read('nope.txt') == nil)\n"
              "for _, bad in ipairs{'../x', '/flash/x', 'a/b', '.hidden', ('x'):rep(40), ''} do\n"
              "  assert(pda.write(bad, 'x') == nil, bad) end\n"
              "local f = pda.files() ; assert(#f == 1 and f[1] == 'a.txt')\n"
              "assert(pda.delete('a.txt') and #pda.files() == 0)\n"
              "return {}"));
    lua_rt_stop();
    CHECK(!fs_exists("/flash/x"));
    CHECK(!fs_exists("/sd/PDA/appdata/x"));

    /* Revision 36: big files written in parts. */
    CHECK(run("assert(pda.append('big.part', 'abc'))\n"
              "assert(pda.append('big.part', 'def'))\n"
              "assert(pda.read('big.part') == 'abcdef')\n"
              "assert(pda.write_at('big.part', 1, 'XY'))\n"
              "assert(pda.write_at('big.part', 5, 'ZZZ'))\n" /* runs past the end */
              "assert(pda.read('big.part') == 'aXYdeZZZ')\n"
              "assert(pda.write_at('big.part', 9, 'x') == nil)\n" /* a gap */
              "assert(pda.write_at('none.part', 0, 'x') == nil)\n"
              "assert(pda.write('big.bin', 'old'))\n"
              "assert(pda.rename('big.part', 'big.bin'))\n" /* replaces it */
              "assert(pda.read('big.bin') == 'aXYdeZZZ' and pda.read('big.part') == nil)\n"
              "assert(pda.rename('none', 'x') == nil and pda.rename('big.bin', '../x') == nil)\n"
              "assert(pda.append('../x', 'y') == nil)\n"
              "assert(pda.delete('big.bin'))\n"
              "return {}"));
    lua_rt_stop();

    /* Finalizers run with hooks off (no watchdog), so the sandbox refuses them. */
    CHECK(run("assert(not pcall(setmetatable, {}, {__gc = function() while true do end end}))\n"
              "local mt = {} ; local t = setmetatable({}, mt) ; mt.__gc = print\n"
              "assert(getmetatable(t) == mt and setmetatable(t, nil) == t)\n"
              "do local c <close> = setmetatable({}, {__close = function() C = 1 end}) end\n"
              "assert(C == 1)\n"
              "return {}"));
    lua_rt_stop();
    CHECK(run("return { stop = function()\n" /* a to-be-closed loop at exit is cut off */
              "  local c <close> = setmetatable({}, {__close = function() while true do end end})\n"
              "end }"));
    lua_rt_stop();
    CHECK(run("return {}")); /* the next app is fine */
    lua_rt_stop();

    /* Controls: bad arguments are Lua errors, not crashes. */
    CHECK(run(
        "assert(not pcall(pda.button, {id = 0}))\n"
        "pda.button{id = 1, text = 'A'}\n"
        "assert(not pcall(pda.button, {id = 1}))\n"
        "for i = 2, 256 do pda.label{id = i, text = 'x'} end\n"
        "assert(not pcall(pda.label, {id = 999}))\n"
        "pda.remove(5) ; pda.label{id = 999, text = 'reused'}\n"
        "assert(not pcall(pda.set, 1000, 'x'))\n"
        "pda.clear_controls()\n"
        "pda.list{id = 1, items = {'a', 'b', 3}, sel = 2} ; assert(pda.get(1) == 2)\n"
        "pda.items(1, {}) ; assert(pda.get(1) == nil)\n"
        "pda.field{id = 2, text = ('y'):rep(50), max = 10} ; assert(pda.get(2) == ('y'):rep(10))\n"
        "pda.checkbox{id = 3, on = true} ; assert(pda.get(3) == true)\n"
        "pda.rect(-100000, -5, 1e6, 1e6) ; pda.line(0, 0, 1e9, -1e9)\n"
        "assert(not pcall(pda.bitmap, 0, 0, 8, 8, 'short'))\n"
        "assert(not pcall(pda.text, 0, 0, 'x', 'nofont'))\n"
        "assert(not pcall(pda.menu, {{'M', {1, 'a'}, {2, 'b'}, {3, 'c'}, {4, 'd'}, {5, 'e'},\n"
        "  {6, 'f'}, {7, 'g'}, {8, 'h'}, {9, 'i'}, {10, 'j'}, {11, 'k'}}}))\n"
        "collectgarbage() ; collectgarbage()\n"
        "pda.write('out.txt', pda.get(1) == nil and 'controls ok' or 'bad')\n"
        "return {}"));
    CHECK(!strcmp(read_out(), "controls ok"));
    lua_rt_stop();

    /* Packages: manifest checks. */
    pkg_info_t info;
    put(DIR "/manifest.json", "{\"name\":\"T\",\"version\":\"1\",\"api\":1}");
    CHECK(pkg_read_manifest(DIR, "t", &info));
    CHECK(!strcmp(info.name, "T") && info.api == 1 && !info.categories[0]);
    /* "categories": best first, up to 4; bad, repeated and non-text names left out. */
    put(DIR "/manifest.json",
        "{\"api\":1,\"categories\":[\"Radio\",\"\",\"All\",\" Pad\",\"radio\",7,"
        "\"Twenty-one characters\",\"Communication\",\"Games\",\"Unfiled\",\"Utilities\","
        "\"Fifth\"]}");
    CHECK(pkg_read_manifest(DIR, "t", &info));
    CHECK(!strcmp(info.categories, "Radio\nCommunication\nGames\nUtilities"));
    put(DIR "/manifest.json", "{\"api\":1,\"categories\":\"Games\"}"); /* not a list */
    CHECK(pkg_read_manifest(DIR, "t", &info) && !info.categories[0]);
    put(DIR "/manifest.json", "{\"api\":1,\"categories\":[\"" PDA_CAT_GAMES "\"]}");
    CHECK(pkg_read_manifest(DIR, "t", &info) && !strcmp(info.categories, "Games"));
    put(DIR "/manifest.json", "{\"name\":\"T\"}");
    CHECK(!pkg_read_manifest(DIR, "t", &info)); /* no api */
    put(DIR "/manifest.json", "{\"name\":");
    CHECK(!pkg_read_manifest(DIR, "t", &info));
    /* A "native" name that can't be used makes it no app, whichever key comes first
     * (it used to be a Lua app when "api" came after it; DIR has a main.lua). */
    put(DIR "/manifest.json", "{\"native\":\"my app.bin\",\"api\":1}");
    CHECK(!pkg_read_manifest(DIR, "t", &info));
    put(DIR "/manifest.json", "{\"api\":1,\"native\":\"my app.bin\"}");
    CHECK(!pkg_read_manifest(DIR, "t", &info));
    /* Installed = in the card's PDA/apps; too-new API and broken packages are skipped;
     * the list follows the card; remove deletes the app and its data. */
    put("/sd/PDA/apps/x.pda/main.lua", "return {}");
    put("/sd/PDA/apps/x.pda/manifest.json", "{\"name\":\"X\",\"version\":\"2\",\"api\":1}");
    put("/sd/PDA/apps/x.pda/lib/util.lua", "return 1");
    put("/sd/PDA/apps/x.pda/icon.pbm", "P1\n2 2\n1 0\n0 1\n");
    put("/sd/PDA/apps/new.pda/main.lua", "return {}");
    put("/sd/PDA/apps/new.pda/manifest.json", "{\"name\":\"New\",\"api\":99}");
    put("/sd/PDA/apps/bad.pda/manifest.json", "{\"name\":\"Bad\",\"api\":1}"); /* no main */
    pkg_scan();
    CHECK_EQ(pkg_count(), 1);
    CHECK(pkg_find("x") && !pkg_find("new") && !pkg_find("bad"));
    CHECK(pkg_find("x") && pkg_find("x")->has_icon && pkg_find("x")->icon[15 * 4 + 1] == 0x01 &&
          pkg_find("x")->icon[16 * 4 + 2] == 0x80); /* 2x2, centred at 15,15 */
    put("/sd/PDA/apps/a.pda/main.lua", "return {}");
    put("/sd/PDA/apps/a.pda/manifest.json", "{\"name\":\"A\",\"api\":1}");
    pkg_refresh(); /* nothing says the card changed: no rescan */
    CHECK_EQ(pkg_count(), 1);
    pkg_invalidate(); /* as after a USB sync */
    pkg_refresh();
    CHECK_EQ(pkg_count(), 2);
    CHECK(!strcmp(pkg_get(0)->info.name, "A") && !strcmp(pkg_get(1)->info.name, "X"));
    put("/sd/PDA/appdata/x/save.txt", "data");
    CHECK_EQ(pkg_remove("x"), 0);
    CHECK(!fs_exists("/sd/PDA/apps/x.pda") && !fs_exists("/sd/PDA/appdata/x") && !pkg_find("x"));
    CHECK(pkg_remove("../x") < 0);

    /* No set number of apps: 100 (more than the old 24-app list and 64-entry launcher)
     * are all listed, in name order; the list has room for thousands. */
    CHECK(pkg_capacity() >= 2000);
    for (int i = 0; i < 100; i++) {
        char path[96], man[96];
        snprintf(path, sizeof(path), "/sd/PDA/apps/m%03d.pda/main.lua", 99 - i);
        put(path, "return {}");
        snprintf(path, sizeof(path), "/sd/PDA/apps/m%03d.pda/manifest.json", 99 - i);
        snprintf(man, sizeof(man), "{\"name\":\"Many %03d\",\"api\":1}", 99 - i);
        put(path, man);
    }
    pkg_scan();
    CHECK_EQ(pkg_count(), 101); /* and "A" */
    CHECK(!strcmp(pkg_get(0)->info.name, "A") && !strcmp(pkg_get(1)->info.name, "Many 000") &&
          !strcmp(pkg_get(100)->info.name, "Many 099"));
    CHECK(pkg_find("m042") && !strcmp(pkg_find("m042")->info.name, "Many 042"));

    CHECK(pkg_valid_id("hello_2-x"));
    CHECK(!pkg_valid_id("Hello") && !pkg_valid_id("") && !pkg_valid_id("a/b") &&
          !pkg_valid_id("abcdefghijklmnopqrstuvwxy"));

    return g_test_failures;
}

/*
 * C stack budget. Lua runs on the UI task's stack, so the nastiest cases above (C stack
 * overflow, deep parser nesting, errors unwinding) run on a thread whose stack is painted
 * first; the untouched part shows the high-water mark. Host frames (x86-64, -O0) are
 * bigger than the firmware's (Cortex-M33, -O2), so this is an upper bound for the UI task.
 */
#define STACK_SIZE (512 * 1024)
/* Host bounds that catch a regression (say, a higher LUAI_MAXCCALLS). The firmware figure
 * comes from -fstack-usage instead; see lua/lua_user.h and UI_STACK_WORDS in main.c. */
#ifdef __OPTIMIZE__
#define STACK_LIMIT (96 * 1024)
#else
#define STACK_LIMIT (320 * 1024)
#endif

static void *thread_main(void *arg)
{
    (void)arg;
    tests();
    return NULL;
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    static uint8_t stack[STACK_SIZE] __attribute__((aligned(64)));
    memset(stack, 0xA5, sizeof(stack));
    g_stack = stack;
    g_stack_size = sizeof(stack);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstack(&attr, stack, sizeof(stack));
    pthread_t t;
    if (pthread_create(&t, &attr, thread_main, NULL) != 0) {
        fprintf(stderr, "cannot start the test thread\n");
        return 2;
    }
    pthread_join(t, NULL);
    size_t used = stack_used(); /* the stack grows down from the end */
    printf("C stack high-water mark: %zu bytes (host)\n", used);
    CHECK(used < STACK_LIMIT);
    TEST_MAIN_END();
}
