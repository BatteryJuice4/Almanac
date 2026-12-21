/* test_simlib.c — the simulator as a library (sim/simlib.h): the device runs on a worker
 * thread, frames and log lines reach the host, input and script commands reach the
 * device, it quits, and it can be started again. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "os/ed25519.h"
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

/* What the work cost (simlib_host_t.work): the last report of each kind for app "busy". */
static simlib_work_t s_work[SIMLIB_WHY_COMMAND + 1];
static int s_works[SIMLIB_WHY_COMMAND + 1];
static void on_work(void *ctx, const simlib_work_t *w)
{
    (void)ctx;
    if (strcmp(w->app, "busy") != 0) {
        return;
    }
    pthread_mutex_lock(&s_lock);
    s_work[w->why] = *w;
    s_works[w->why]++;
    pthread_mutex_unlock(&s_lock);
}

static bool worked(simlib_why_t why, int n, simlib_work_t *out)
{
    for (int i = 0; i < 1000; i++) {
        pthread_mutex_lock(&s_lock);
        bool there = s_works[why] >= n;
        *out = s_work[why];
        pthread_mutex_unlock(&s_lock);
        if (there) {
            return true;
        }
        usleep(10000);
    }
    return false;
}

static simlib_options_t s_opt;
static const simlib_host_t s_host = {NULL, on_frame, on_log, NULL, on_shell};
static const simlib_host_t s_debug_host = {NULL, on_frame, on_log, on_paused, NULL};
static double s_line_ms[8]; /* by the script's line */
static void on_script_work(void *ctx, const simlib_work_t *w)
{
    (void)ctx;
    CHECK(w->kinstr >= 0);
    if (w->line >= 0 && w->line < 8) {
        s_line_ms[w->line] += w->cpu_ms + w->lcd_ms + w->storage_ms;
    }
}
/* The moments of an app: calls and variables. */
static char s_moments[16][1024];
static int s_nmoments;
static void on_moment(void *ctx, const simlib_moment_t *m)
{
    (void)ctx;
    if (s_nmoments < 16) {
        char *o = s_moments[s_nmoments++];
        size_t n = (size_t)snprintf(o, 1024, "%s: %s |", m->app, m->calls);
        for (int i = 0; i < m->nvars && n < 900; i++) {
            n += (size_t)snprintf(o + n, 1024 - n, " %s=%s", m->vars[i].name, m->vars[i].value);
        }
    }
}
static bool moment_has(const char *calls, const char *vars)
{
    for (int i = 0; i < s_nmoments; i++) {
        if (strstr(s_moments[i], calls) && strstr(s_moments[i], vars)) {
            return true;
        }
    }
    printf("%s\n", s_log);
    printf("no moment '%s' with '%s' in:\n", calls, vars);
    for (int i = 0; i < s_nmoments; i++) {
        printf("  %s\n", s_moments[i]);
    }
    return false;
}
static const simlib_host_t s_work_host = {NULL, on_frame, on_log, on_paused, NULL, on_work};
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

static void unhex(const char *h, uint8_t *out)
{
    for (size_t i = 0; h[2 * i]; i++) {
        unsigned v;
        sscanf(h + 2 * i, "%2x", &v);
        out[i] = (uint8_t)v;
    }
}

/* simlib_sign against RFC 8032 7.1's first two test vectors, and checked by the OS's verifier. */
static void test_sign(void)
{
    static const char *const vec[2][4] = {
        {"9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
         "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
         "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
         "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
        {"4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
         "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
         "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
         "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"},
    };
    for (int v = 0; v < 2; v++) {
        uint8_t seed[32], pub[32], want_pub[32], msg[8] = {0}, sig[64], want_sig[64];
        unhex(vec[v][0], seed);
        unhex(vec[v][1], want_pub);
        unhex(vec[v][2], msg);
        unhex(vec[v][3], want_sig);
        size_t len = strlen(vec[v][2]) / 2;
        simlib_sign_key(seed, pub);
        CHECK(memcmp(pub, want_pub, 32) == 0);
        simlib_sign(seed, msg, len, sig);
        CHECK(memcmp(sig, want_sig, 64) == 0);
        CHECK(ed25519_verify(sig, msg, len, pub));
    }
    uint8_t seed[32], pub[32], sig[64];
    for (int i = 0; i < 32; i++) {
        seed[i] = (uint8_t)(i * 7 + 3);
    }
    static const char text[] = "{\"store\": 1, \"apps\": []}";
    simlib_sign_key(seed, pub);
    simlib_sign(seed, text, sizeof(text) - 1, sig);
    CHECK(ed25519_verify(sig, text, sizeof(text) - 1, pub));
    sig[40] ^= 1;
    CHECK(!ed25519_verify(sig, text, sizeof(text) - 1, pub));
}

int main(int argc, char **argv)
{
    test_sign();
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
    simlib_command("frobnicate"); /* a bad one is reported in the log, not fatal */
    CHECK(log_has("command: unknown or malformed command 'frobnicate'"));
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
    s_opt = (simlib_options_t){.data_dir = dir, .app = "calc", .panel = "jdi027",
                               .commands = "log commands before the app\n# a note\nwifi join HomeNet secret123\n"
                                           "web pretend https://api.example.com/v1/* -"};
    CHECK_EQ(pthread_create(&t, NULL, run, NULL), 0);
    CHECK(log_has("commands before the app"));
    CHECK(log_has("joined HomeNet")); /* joined before the app starts */
    CHECK(log_has("os: starting app 'calc'"));
    CHECK(frame_of_height(400));
    simlib_command("power battery 3300"); /* empty: the next device starts with it */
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
    simlib_command("power battery 3900");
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

    /* What work costs, at this PC's speed: the start, a tap that computes, one that takes
     * memory; and a loop already running can still be paused. */
    snprintf(path, sizeof(path), "%s/sd/PDA/apps/busy.pda", dir);
    snprintf(cmd, sizeof(cmd), "mkdir -p '%s'", path);
    CHECK_EQ(system(cmd), 0);
    snprintf(file, sizeof(file), "%s/main.lua", path);
    fp = fopen(file, "w");
    CHECK(fp != NULL);
    fputs("local app, keep = {}, {}\n"
          "function app.start() pda.title('Busy') end\n"
          "function app.pen_up(x, y)\n"
          "  if y < 100 then\n"
          "    local n = 0\n"
          "    for i = 1, 2000000 do n = n + i % 7 end\n"
          "    print('sum ' .. n)\n"
          "  else\n"
          "    for i = 1, 200 do keep[#keep + 1] = ('x'):rep(1000) .. i end\n"
          "    pda.frames(25)\n"
          "  end\n"
          "end\n"
          "function app.frame(dt, n) if n >= 40 then pda.frames(0) end end\n"
          "function app.key(k)\n"
          "  print('looping')\n"
          "  local go = true\n"
          "  while go do\n"
          "    go = go and true\n" /* 16 */
          "  end\n"
          "end\n"
          "return app\n",
          fp);
    fclose(fp);
    snprintf(file, sizeof(file), "%s/manifest.json", path);
    fp = fopen(file, "w");
    CHECK(fp != NULL);
    fputs("{\"name\": \"Busy\", \"version\": \"1\", \"api\": 1}", fp);
    fclose(fp);
    clear_log();
    s_run_host = &s_work_host;
    s_opt = (simlib_options_t){.data_dir = dir, .app = "busy"};
    CHECK_EQ(pthread_create(&t, NULL, run, NULL), 0);
    simlib_work_t st, w1, w2;
    CHECK(worked(SIMLIB_WHY_START, 1, &st));
    CHECK_EQ(st.kind, SIMLIB_APP_LUA);
    CHECK_EQ(st.lua.size, 3072 * 1024); /* Rev 1's */
    CHECK_EQ(st.heap.size, 4096 * 1024);
    CHECK(st.lua.used > 1000 && st.lua.peak >= st.lua.used);
    CHECK(st.draws > 0 && st.lcd_ms > 20); /* a whole frame at 2 MHz is about 40 ms */
    CHECK(st.storage_ms > 0);
    simlib_pen(SIMLIB_PEN_DOWN, 120, 60);
    simlib_pen(SIMLIB_PEN_UP, 120, 60);
    CHECK(worked(SIMLIB_WHY_PEN_UP, 1, &w1));
    CHECK(w1.host_ms > 1 && w1.cpu_ms > w1.host_ms * 2); /* slower there than here */
    CHECK(w1.cpu_ms > 200);
    simlib_pen(SIMLIB_PEN_DOWN, 120, 200);
    simlib_pen(SIMLIB_PEN_UP, 120, 200);
    CHECK(worked(SIMLIB_WHY_PEN_UP, 2, &w2));
    CHECK(w2.lua.used > w1.lua.used + 190000);
    CHECK(w2.lua.peak >= w2.lua.used);
    CHECK(w2.cpu_ms < w1.cpu_ms);
    CHECK_EQ(w1.fps_asked, 0);
    /* frames (revision 66): what was asked and how many came in the last second */
    bool counted = false;
    for (int i = 0; i < 300 && !counted; i++) {
        pthread_mutex_lock(&s_lock);
        counted = s_work[SIMLIB_WHY_OTHER].fps_asked == 25 && s_work[SIMLIB_WHY_OTHER].fps >= 20;
        pthread_mutex_unlock(&s_lock);
        usleep(10000);
    }
    CHECK(counted);
    usleep(800000); /* its 40 frames end */
    stops = s_stops;
    simlib_key(SIMLIB_KEY_UP, true);
    CHECK(log_has("busy: looping"));
    simlib_debug(SIMLIB_DEBUG_PAUSE);
    CHECK(stopped(stops + 1, "pause busy/main.lua:1", "go=true"));
    simlib_quit(); /* the watchdog ends the loop */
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
    /* What each line of it cost. */
    simlib_host_t costs = {NULL, NULL, on_log, NULL, NULL, on_script_work};
    sf = fopen(script, "w");
    CHECK(sf != NULL);
    fputs("wait 100\n\ntap 100 100\ncheck first\n", sf);
    fclose(sf);
    CHECK_EQ(simlib_run_script(&so, &sc, &costs), 1); /* (a digit more on the screen) */
    CHECK(s_line_ms[0] > 0); /* the start */
    CHECK(s_line_ms[3] > 0 && s_line_ms[2] == 0);

    /* Looking back: what was called and what the variables were after it. */
    snprintf(path, sizeof(path), "%s/sd/PDA/apps/look.pda", dir);
    snprintf(cmd, sizeof(cmd), "mkdir -p '%s'", path);
    CHECK_EQ(system(cmd), 0);
    snprintf(path, sizeof(path), "%s/sd/PDA/apps/look.pda/manifest.json", dir);
    sf = fopen(path, "w");
    CHECK(sf != NULL);
    fputs("{\"name\": \"Look\", \"api\": 1}", sf);
    fclose(sf);
    snprintf(path, sizeof(path), "%s/sd/PDA/apps/look.pda/util.lua", dir);
    sf = fopen(path, "w");
    CHECK(sf != NULL);
    fputs("local u, calls = {}, 0\nfunction u.call() calls = calls + 1 end\nreturn u\n", sf);
    fclose(sf);
    snprintf(path, sizeof(path), "%s/sd/PDA/apps/look.pda/main.lua", dir);
    sf = fopen(path, "w");
    CHECK(sf != NULL);
    fputs("local util = require('util')\n"
          "local count, seen = 0, {}\n"
          "total = 10\n"
          "local app = {mode = 'a'}\n"
          "local function add(n) count = count + n seen[#seen + 1] = count end\n"
          "function app.start() pda.button{id = 1, x = 20, y = 60, w = 90, h = 40, text = 'Go'} end\n"
          "function app.pen_move(x, y) end\n"
          "function app.control(id, v) add(2) util.call() total = total - 1 app.mode = 'b' end\n"
          "function app.draw() end\n"
          "return app\n",
          sf);
    fclose(sf);
    simlib_host_t look = {.log = on_log, .moment = on_moment};
    sf = fopen(script, "w");
    CHECK(sf != NULL);
    fputs("wait 100\ntap 60 80\nwait 100\ntap 60 80\nwait 100\n", sf);
    fclose(sf);
    so = (simlib_options_t){.data_dir = dir, .app = "look"};
    CHECK_EQ(simlib_run_script(&so, &sc, &look), 0);
    CHECK(moment_has("look: app.start(), app.draw()", " app.mode=\"a\" calls=0 count=0 seen={} total=10"));
    CHECK(moment_has("app.control(1, true)", " app.mode=\"b\" calls=1 count=2 seen={2} total=9"));
    CHECK(moment_has("app.control(1, true)", " calls=2 count=4 seen={2, 4} total=8"));
    sf = fopen(script, "w");
    CHECK(sf != NULL);
    fputs("wait 100\ncheck first\n", sf);
    fclose(sf);
    so = (simlib_options_t){.data_dir = dir, .clean = true, .app = "calc"};
    so.app = "memo";
    CHECK_EQ(simlib_run_script(&so, &sc, NULL), 1);
    snprintf(path, sizeof(path), "%s/first.actual.png", refs);
    CHECK(access(path, R_OK) == 0);
    simlib_script_t none = {.path = "/no/such/script.txt"};
    CHECK_EQ(simlib_run_script(&so, &none, NULL), -1);
    TEST_MAIN_END();
}
