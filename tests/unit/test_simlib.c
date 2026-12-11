/* test_simlib.c — the simulator as a library (sim/simlib.h): the device runs on a worker
 * thread, frames and log lines reach the host, input and script commands reach the
 * device, it quits, and it can be started again. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "simlib.h"
#include "test.h"

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static int s_frames, s_w, s_h;
static uint32_t s_corner; /* the top-left pixel of the last frame */
static char s_log[8192];  /* "tag: msg" lines */

static void on_frame(void *ctx, const uint32_t *rgb, int w, int h)
{
    (void)ctx;
    pthread_mutex_lock(&s_lock);
    s_frames++;
    s_w = w;
    s_h = h;
    s_corner = rgb[0];
    pthread_mutex_unlock(&s_lock);
}

static void on_log(void *ctx, int level, const char *tag, const char *msg)
{
    (void)ctx;
    (void)level;
    pthread_mutex_lock(&s_lock);
    size_t n = strlen(s_log);
    snprintf(s_log + n, sizeof(s_log) - n, "%s: %s\n", tag, msg);
    pthread_mutex_unlock(&s_lock);
}

/* The debugger: the last stop, as text. */
static int s_stops;
static char s_stop[2048]; /* "reason file:line function | name=value; ... || caller..." */

static void on_paused(void *ctx, const simlib_stop_t *st)
{
    (void)ctx;
    pthread_mutex_lock(&s_lock);
    int n = snprintf(s_stop, sizeof(s_stop), "%s", st->reason);
    for (int f = 0; f < st->nframes && n < (int)sizeof(s_stop); f++) {
        const simlib_frame_t *fr = &st->frames[f];
        n += snprintf(s_stop + n, sizeof(s_stop) - n, " %s%s:%d %s |", f ? "|| " : "", fr->file,
                      fr->line, fr->function);
        for (int v = 0; v < fr->nvars && n < (int)sizeof(s_stop); v++) {
            n += snprintf(s_stop + n, sizeof(s_stop) - n, " %s%s=%s;", fr->vars[v].upvalue ? "^" : "",
                          fr->vars[v].name, fr->vars[v].value);
        }
    }
    s_stops++;
    pthread_mutex_unlock(&s_lock);
}

/* Waits up to 5 s for stop number `n`, then checks its text starts with `head` and
 * contains `has` (if given). */
static bool stopped(int n, const char *head, const char *has)
{
    for (int i = 0; i < 500; i++) {
        pthread_mutex_lock(&s_lock);
        bool there = s_stops >= n;
        bool ok = there && !strncmp(s_stop, head, strlen(head)) && (!has || strstr(s_stop, has));
        if (there && !ok) {
            fprintf(stderr, "stop %d: %s\n", n, s_stop);
        }
        pthread_mutex_unlock(&s_lock);
        if (there) {
            return ok;
        }
        usleep(10000);
    }
    fprintf(stderr, "no stop %d (wanted %s)\n", n, head);
    return false;
}

static char s_shell[8192]; /* what the device's command line wrote (simlib_shell) */
static void on_shell(void *ctx, const char *s, int n)
{
    (void)ctx;
    pthread_mutex_lock(&s_lock);
    size_t len = strlen(s_shell);
    if (len + (size_t)n < sizeof(s_shell)) {
        memcpy(s_shell + len, s, (size_t)n);
        s_shell[len + (size_t)n] = '\0';
    }
    pthread_mutex_unlock(&s_lock);
}

/* Waits up to 5 s for text from the command line. */
static bool shell_has(const char *text)
{
    for (int i = 0; i < 500; i++) {
        pthread_mutex_lock(&s_lock);
        bool found = strstr(s_shell, text) != NULL;
        pthread_mutex_unlock(&s_lock);
        if (found) {
            return true;
        }
        usleep(10000);
    }
    return false;
}

static simlib_options_t s_opt;
static const simlib_host_t s_host = {NULL, on_frame, on_log, NULL, on_shell};
static const simlib_host_t s_debug_host = {NULL, on_frame, on_log, on_paused, NULL};
static const simlib_host_t *s_run_host = &s_host;
static int s_rc = -1;

static void *run(void *arg)
{
    (void)arg;
    s_rc = simlib_run(&s_opt, s_run_host);
    return NULL;
}

/* Waits up to 5 s for text in the log. */
static bool log_has(const char *text)
{
    for (int i = 0; i < 500; i++) {
        pthread_mutex_lock(&s_lock);
        bool found = strstr(s_log, text) != NULL;
        pthread_mutex_unlock(&s_lock);
        if (found) {
            return true;
        }
        usleep(10000);
    }
    return false;
}

/* Waits up to 5 s for a frame of the given height (frames can follow the log lines). */
static bool frame_of_height(int h)
{
    for (int i = 0; i < 500; i++) {
        pthread_mutex_lock(&s_lock);
        bool ok = s_frames > 0 && s_h == h;
        pthread_mutex_unlock(&s_lock);
        if (ok) {
            return true;
        }
        usleep(10000);
    }
    return false;
}

static void clear_log(void)
{
    pthread_mutex_lock(&s_lock);
    s_log[0] = '\0';
    pthread_mutex_unlock(&s_lock);
}

int main(int argc, char **argv)
{
    char dir[512];
    snprintf(dir, sizeof(dir), "%s", argc > 1 ? argv[1] : "simlib-data");

    int w, h, pitch;
    CHECK(simlib_panel_size("ls044", &w, &h, &pitch));
    CHECK_EQ(w, 240);
    CHECK_EQ(h, 320);
    CHECK(simlib_panel_size("jdi027", &w, &h, &pitch));
    CHECK_EQ(h, 400);
    CHECK(!simlib_panel_size("nope", &w, &h, &pitch));
    simlib_options_t bad = {0};
    CHECK_EQ(simlib_run(&bad, &s_host), 2); /* no data folder */

    /* First run: a fresh device, the launcher. */
    s_opt = (simlib_options_t){.data_dir = dir, .clean = true};
    pthread_t t;
    CHECK_EQ(pthread_create(&t, NULL, run, NULL), 0);
    CHECK(log_has("os: starting app 'launcher'"));
    CHECK(frame_of_height(320));
    pthread_mutex_lock(&s_lock);
    CHECK_EQ(s_w, 240);
    pthread_mutex_unlock(&s_lock);

    simlib_key(SIMLIB_KEY_APP4, true); /* Memo Pad */
    simlib_key(SIMLIB_KEY_APP4, false);
    CHECK(log_has("os: starting app 'memo'"));

    simlib_key(SIMLIB_KEY_HOME, true); /* a silkscreen key: back to the launcher */
    simlib_key(SIMLIB_KEY_HOME, false);
    CHECK(log_has("os: app 'memo' stopped"));

    simlib_command("power battery 3600"); /* a script command reaches the fakes */
    CHECK(log_has("battery"));
    simlib_command("frobnicate"); /* a bad one is reported, not fatal */
    CHECK(log_has("starting app 'launcher'"));

    /* the device's command line for the host: a greeting, a command, its answer */
    simlib_shell(NULL, 60);
    CHECK(shell_has("Almanac command line"));
    simlib_shell("echo shell works\r", 0);
    CHECK(shell_has("shell works\r\n"));
    simlib_shell("cd /PDA\rpwd\r", 0);
    CHECK(shell_has("/PDA\r\n"));

    simlib_set_color(true);
    simlib_pen(SIMLIB_PEN_DOWN, 120, 100);
    simlib_pen(SIMLIB_PEN_UP, 120, 100);

    simlib_quit();
    CHECK_EQ(pthread_join(t, NULL), 0);
    CHECK_EQ(s_rc, 0);

    /* Second run in the same process: the data is still there, another first app. */
    clear_log();
    s_opt = (simlib_options_t){.data_dir = dir, .app = "calc", .panel = "jdi027"};
    CHECK_EQ(pthread_create(&t, NULL, run, NULL), 0);
    CHECK(log_has("os: starting app 'calc'"));
    CHECK(frame_of_height(400));
    simlib_quit();
    CHECK_EQ(pthread_join(t, NULL), 0);
    CHECK_EQ(s_rc, 0);

    /* A quit sent before the device has started still stops it. */
    s_opt = (simlib_options_t){.data_dir = dir};
    simlib_quit();
    CHECK_EQ(pthread_create(&t, NULL, run, NULL), 0);
    CHECK_EQ(pthread_join(t, NULL), 0);
    CHECK_EQ(s_rc, 0);

    /* An unknown first app falls back to the launcher. */
    clear_log();
    s_opt = (simlib_options_t){.data_dir = dir, .app = "nosuchapp"};
    CHECK_EQ(pthread_create(&t, NULL, run, NULL), 0);
    CHECK(log_has("starting app 'launcher'"));
    simlib_quit();
    CHECK_EQ(pthread_join(t, NULL), 0);

    /* The debugger: a breakpoint, steps in, over and out, variables, pause, and a quit
     * while paused. */
    char path[700];
    snprintf(path, sizeof(path), "%s/sd/PDA/apps/dbg.pda", dir);
    char cmd[800];
    snprintf(cmd, sizeof(cmd), "mkdir -p '%s'", path);
    CHECK_EQ(system(cmd), 0);
    static const char *const lua_src =
        "local app = {}\n"                         /* 1 */
        "local count = 0\n"                        /* 2 */
        "local function add(n)\n"                  /* 3 */
        "  local t = {n = n, list = {1, 2}}\n"     /* 4 */
        "  count = count + n\n"                    /* 5 */
        "  return t\n"                             /* 6 */
        "end\n"                                    /* 7 */
        "function app.start()\n"                   /* 8 */
        "  local x = 10\n"                         /* 9 */
        "  add(x)\n"                               /* 10 */
        "  print('after add ' .. count)\n"         /* 11 */
        "end\n"                                    /* 12 */
        "function app.pen_down(x, y)\n"            /* 13 */
        "  print('pen ' .. x)\n"                   /* 14 */
        "end\n"                                    /* 15 */
        "return app\n";                            /* 16 */
    char file[760];
    snprintf(file, sizeof(file), "%s/main.lua", path);
    FILE *fp = fopen(file, "w");
    CHECK(fp != NULL);
    fputs(lua_src, fp);
    fclose(fp);
    snprintf(file, sizeof(file), "%s/manifest.json", path);
    fp = fopen(file, "w");
    CHECK(fp != NULL);
    fputs("{\"name\": \"Dbg\", \"version\": \"1\", \"api\": 1}", fp);
    fclose(fp);

    clear_log();
    simlib_break_clear();
    simlib_break("dbg/main.lua", 10, true);
    simlib_break("dbg/main.lua", 99, true); /* never reached */
    s_run_host = &s_debug_host;
    s_opt = (simlib_options_t){.data_dir = dir, .app = "dbg"};
    CHECK_EQ(pthread_create(&t, NULL, run, NULL), 0);
    CHECK(stopped(1, "breakpoint dbg/main.lua:10 ", " x=10;"));
    CHECK(stopped(1, "breakpoint", " ^count=0;")); /* an upvalue */
    simlib_debug(SIMLIB_DEBUG_STEP_IN);
    CHECK(stopped(2, "step dbg/main.lua:4 add | n=10;", "|| dbg/main.lua:10 ")); /* the caller below */
    simlib_debug(SIMLIB_DEBUG_STEP_OVER);
    CHECK(stopped(3, "step dbg/main.lua:5 ", " t={"));
    CHECK(stopped(3, "step", "n = 10"));
    CHECK(stopped(3, "step", "list = {…}"));
    simlib_debug(SIMLIB_DEBUG_STEP_OUT);
    CHECK(stopped(4, "step dbg/main.lua:11 app.start | x=10;", " ^count=10;"));
    simlib_debug(SIMLIB_DEBUG_CONTINUE);
    CHECK(log_has("lua: dbg: after add 10"));
    /* Pause: the app is idle, so it stops at the next line it runs. */
    simlib_debug(SIMLIB_DEBUG_PAUSE);
    simlib_pen(SIMLIB_PEN_DOWN, 120, 100);
    CHECK(stopped(5, "pause dbg/main.lua:14 app.pen_down | x=120;", NULL));
    simlib_debug(SIMLIB_DEBUG_CONTINUE);
    simlib_pen(SIMLIB_PEN_UP, 120, 100);
    CHECK(log_has("lua: dbg: pen 120"));
    /* A quit while paused lets the app go on and the device stop. */
    simlib_break("dbg/main.lua", 14, true);
    simlib_pen(SIMLIB_PEN_DOWN, 50, 100);
    CHECK(stopped(6, "breakpoint dbg/main.lua:14 ", " x=50;"));
    simlib_quit();
    CHECK_EQ(pthread_join(t, NULL), 0);
    CHECK_EQ(s_rc, 0);

    /* A quit sent before the run starts also lets a breakpoint in start() go (it used
     * to wait there for ever), and the run after that stops at breakpoints again. */
    simlib_break("dbg/main.lua", 10, true);
    int stops = s_stops;
    simlib_quit();
    CHECK_EQ(pthread_create(&t, NULL, run, NULL), 0);
    CHECK_EQ(pthread_join(t, NULL), 0);
    CHECK_EQ(s_rc, 0);
    CHECK_EQ(s_stops, stops);
    CHECK_EQ(pthread_create(&t, NULL, run, NULL), 0);
    CHECK(stopped(stops + 1, "breakpoint dbg/main.lua:10 ", NULL));
    simlib_quit();
    CHECK_EQ(pthread_join(t, NULL), 0);
    simlib_break_clear();

    /* A test script, headless: its pictures made, then compared (same screen: no
     * failures; another app: the check fails and what was seen is written). */
    char script[600], refs[600];
    snprintf(script, sizeof(script), "%s-script/t.txt", dir); /* not in the data: cleaned */
    snprintf(refs, sizeof(refs), "%s-script/ref", dir);
    snprintf(cmd, sizeof(cmd), "mkdir -p '%s'", refs);
    CHECK_EQ(system(cmd), 0);
    FILE *sf = fopen(script, "w");
    CHECK(sf != NULL);
    fputs("wait 100\ncheck first\n", sf);
    fclose(sf);
    simlib_options_t so = {.data_dir = dir, .clean = true, .app = "calc"};
    simlib_script_t sc = {.path = script, .ref_dir = refs, .update_refs = true};
    CHECK_EQ(simlib_run_script(&so, &sc, NULL), 0);
    snprintf(path, sizeof(path), "%s/first.png", refs);
    CHECK(access(path, R_OK) == 0);
    sc.update_refs = false;
    CHECK_EQ(simlib_run_script(&so, &sc, &s_host), 0);
    so.app = "memo";
    CHECK_EQ(simlib_run_script(&so, &sc, NULL), 1);
    snprintf(path, sizeof(path), "%s/first.actual.png", refs);
    CHECK(access(path, R_OK) == 0);
    simlib_script_t none = {.path = "/no/such/script.txt"};
    CHECK_EQ(simlib_run_script(&so, &none, NULL), -1);
    TEST_MAIN_END();
}
