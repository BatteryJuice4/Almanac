/*
 * simlib.c — the simulator as a library (simlib.h): a front end (sim_front_t) that hands
 * frames and log lines to the embedding program and takes its input from a queue.
 */
#include "simlib.h"

#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "apps/apps.h"
#include "apps/terminal/term_shell.h"
#include "lua/lua_rt.h"
#include "os/native_rt.h"
#include "os/evt.h"
#include "os/os.h"
#include "os/pkg.h"
#include "os/pda_rt.h"
#include "os/pkgzip.h"
#include "os/air.h"
#include "os/appnet.h"
#include "os/bt.h"
#include "os/light.h"
#include "os/net.h"
#include "sim.h"
#include "speed.h"
#include "ui/theme.h"

#define TAG "simlib"

/* The Lua debugger (debug.c). */
void sim_debug_attach(const simlib_host_t *host);
void sim_debug_release(void); /* a quit: let a paused app go on */
void sim_debug_detach(void);
void sim_moment_watch(bool on);
bool sim_moment_take(simlib_moment_t *m); /* false: no Lua app was called since the last */
void sim_debug_reset(void); /* a run ended: the next one starts unreleased */

/* ---- Input queue (any thread -> the OS thread) ------------------------------------------ */

typedef enum { IN_PEN, IN_KEY, IN_COMMAND, IN_COLOR, IN_QUIT, IN_SHELL } in_kind_t;

typedef struct in_item {
    struct in_item *next;
    in_kind_t kind;
    int a, b, c;
    char text[]; /* IN_COMMAND, IN_SHELL */
} in_item_t;

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
/* A quit (its IN_QUIT and its debugger release) and the end of a run (reset and drop)
 * each happen whole: a release must never outlive the quit that came with it. */
static pthread_mutex_t s_quit_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_cond = PTHREAD_COND_INITIALIZER;
static in_item_t *s_head, *s_tail;
static bool s_woken;
static const simlib_host_t *s_host;

/* ---- The device's command line for the host (simlib_shell) ------------------------------ */

/* Its memory: the host's, every block kept in a list and freed when the run ends. */
typedef struct shell_block {
    struct shell_block *next;
    max_align_t data[];
} shell_block_t;
static shell_block_t *s_shell_blocks;
static bool s_shell_on;

static void *shell_alloc(size_t size)
{
    shell_block_t *b = calloc(1, sizeof(*b) + size);
    if (!b) {
        return NULL;
    }
    b->next = s_shell_blocks;
    s_shell_blocks = b;
    return b->data;
}

static void shell_out(const char *s, int n)
{
    if (s_host && s_host->shell_out) {
        s_host->shell_out(s_host->ctx, s, n);
    }
}

static void shell_clear(void)
{
    shell_out("\033[H\033[2J", 7);
}

static const tsh_io_t s_shell_io = {shell_out, shell_clear};

static void shell_end(void)
{
    if (!s_shell_on) {
        return;
    }
    tsh_forget();
    tsh_set_alloc(NULL);
    while (s_shell_blocks) {
        shell_block_t *n = s_shell_blocks->next;
        free(s_shell_blocks);
        s_shell_blocks = n;
    }
    s_shell_on = false;
}

static void shell_item(const struct in_item *it);

static void push(in_kind_t kind, int a, int b, int c, const char *text)
{
    size_t n = text ? strlen(text) + 1 : 0;
    in_item_t *it = malloc(sizeof(*it) + n);
    if (!it) {
        return;
    }
    it->next = NULL;
    it->kind = kind;
    it->a = a;
    it->b = b;
    it->c = c;
    if (text) {
        memcpy(it->text, text, n);
    }
    pthread_mutex_lock(&s_lock);
    if (s_tail) {
        s_tail->next = it;
    } else {
        s_head = it;
    }
    s_tail = it;
    pthread_cond_signal(&s_cond);
    pthread_mutex_unlock(&s_lock);
}

static in_item_t *take_all(void)
{
    in_item_t *it = s_head;
    s_head = s_tail = NULL;
    return it;
}

static void drop_queue(void)
{
    pthread_mutex_lock(&s_lock);
    in_item_t *it = take_all();
    pthread_mutex_unlock(&s_lock);
    while (it) {
        in_item_t *next = it->next;
        free(it);
        it = next;
    }
}

/* ---- Front end ------------------------------------------------------------------------- */

static struct timespec s_start;

static uint64_t lib_ticks(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)(t.tv_sec - s_start.tv_sec) * 1000u +
           (uint64_t)((t.tv_nsec - s_start.tv_nsec) / 1000000);
}

static void lib_present(void)
{
    if (s_host && s_host->frame) {
        s_host->frame(s_host->ctx, sim_panel_pixels(), hal_lcd_info()->width,
                      hal_lcd_info()->height);
    }
}

static void why(simlib_why_t w);

static void handle(const in_item_t *it)
{
    static const evt_key_t keys[] = {KEY_POWER, KEY_APP1, KEY_APP2, KEY_APP3,  KEY_APP4,
                                     KEY_UP,    KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME,
                                     KEY_MENU,  KEY_CALC, KEY_FIND};
    static const int pens[] = {EVT_PEN_DOWN, EVT_PEN_MOVE, EVT_PEN_UP};
    int w = hal_lcd_info()->width, h = hal_lcd_info()->height;
    switch (it->kind) {
    case IN_PEN:
        if (it->a >= 0 && it->a < 3) {
            int x = it->b < 0 ? 0 : it->b >= w ? w - 1 : it->b;
            int y = it->c < 0 ? 0 : it->c >= h ? h - 1 : it->c;
            why(SIMLIB_WHY_PEN_DOWN + (simlib_why_t)it->a);
            sim_post_pen(pens[it->a], x, y);
        }
        break;
    case IN_KEY:
        if (it->a >= 0 && it->a < (int)(sizeof(keys) / sizeof(keys[0]))) {
            why(SIMLIB_WHY_KEY);
            evt_post_key(it->b ? EVT_KEY_DOWN : EVT_KEY_UP, keys[it->a]);
        }
        break;
    case IN_COMMAND: {
        uint32_t wait_ms;
        why(SIMLIB_WHY_COMMAND);
        script_command(it->text, &wait_ms);
        evt_post_simple(EVT_NIL); /* let the loop redraw */
        break;
    }
    case IN_SHELL:
        shell_item(it);
        break;
    case IN_COLOR:
        ui_theme_set_color(it->a != 0);
        evt_post_simple(EVT_NIL);
        break;
    case IN_QUIT:
        os_quit();
        break;
    }
}

static void lib_wait(int32_t wait_ms)
{
    pthread_mutex_lock(&s_lock);
    if (!s_head && !s_woken && wait_ms != 0) {
        if (wait_ms < 0) {
            pthread_cond_wait(&s_cond, &s_lock);
        } else {
            struct timespec t;
            clock_gettime(CLOCK_REALTIME, &t);
            t.tv_sec += wait_ms / 1000;
            t.tv_nsec += (long)(wait_ms % 1000) * 1000000L;
            if (t.tv_nsec >= 1000000000L) {
                t.tv_sec++;
                t.tv_nsec -= 1000000000L;
            }
            pthread_cond_timedwait(&s_cond, &s_lock, &t);
        }
    }
    s_woken = false;
    in_item_t *it = take_all();
    pthread_mutex_unlock(&s_lock);
    while (it) {
        in_item_t *next = it->next;
        handle(it);
        free(it);
        it = next;
    }
}

static void lib_wake(void)
{
    pthread_mutex_lock(&s_lock);
    s_woken = true;
    pthread_cond_signal(&s_cond);
    pthread_mutex_unlock(&s_lock);
}

/* ---- What the work costs (simlib_host_t.work) ------------------------------------------- */

static simlib_why_t s_why; /* what woke the device: the most telling input since it waited */
static const os_app_t *s_work_app;
static size_t s_heap_peak;

static void why(simlib_why_t w)
{
    /* lifting the pen says more than touching or moving; a key or command as it comes */
    if (s_why == SIMLIB_WHY_OTHER || w >= s_why) {
        s_why = w;
    }
}

static void work_hook(void)
{
    speed_work_t t;
    speed_take_work(&t);
    const os_app_t *app = os_current_app();
    if (!s_host || !app) {
        return;
    }
    simlib_moment_t m;
    if (s_host->moment && sim_moment_take(&m)) {
        s_host->moment(s_host->ctx, &m);
    }
    if (!s_host->work) {
        return;
    }
    size_t in_use, peak, spare, size;
    pda_rt_malloc_info(&in_use, &peak, &spare);
    size_t used = os_app_heap_mark() - spare;
    if (app != s_work_app) {
        s_work_app = app;
        s_heap_peak = 0;
        s_why = SIMLIB_WHY_START;
    }
    if (used - in_use + peak > s_heap_peak) {
        s_heap_peak = used - in_use + peak;
    }
    const pkg_t *p = pkg_of(app);
    simlib_work_t w = {
        .app = app->name,
        .kind = !p ? SIMLIB_APP_BUILTIN : p->info.native[0] ? SIMLIB_APP_NATIVE : SIMLIB_APP_LUA,
        .why = s_why,
        .cpu_ms = t.cpu_ms,
        .lcd_ms = t.lcd_ms,
        .storage_ms = t.storage_ms,
        .host_ms = t.host_ms,
        .draws = t.flushes,
        .heap = {(unsigned)used, (unsigned)s_heap_peak,
                 (unsigned)(os_app_heap_mark() + os_app_heap_free())},
        .line = g_sim.script_path ? script_line() : 0,
        .kinstr = t.kinstr,
        .keeps_awake = os_app_is_busy(),
        .wifi = net_enabled() && !air_on(),
        .bluetooth = bt_enabled() && !air_on(),
        .background = os_background(),
        .light = light_level(),
        .net_requests = appnet_requests(),
    };
    if (w.kind == SIMLIB_APP_LUA && lua_rt_alive()) {
        w.lua.used = (unsigned)lua_rt_heap_used(&size);
        w.lua.peak = (unsigned)lua_rt_heap_peak();
        w.lua.size = (unsigned)size;
    }
    s_why = SIMLIB_WHY_OTHER;
    s_host->work(s_host->ctx, &w);
}

static void work_begin(void)
{
    s_work_app = NULL;
    s_why = SIMLIB_WHY_OTHER;
    bool on = s_host && s_host->work, moments = s_host && s_host->moment;
    speed_watch(on);
    sim_moment_watch(moments);
    g_sim_work_hook = on || moments ? work_hook : NULL;
}

static void work_end(void)
{
    g_sim_work_hook = NULL;
    sim_moment_watch(false);
    speed_watch(false);
}

static const sim_front_t s_front = {lib_present, lib_ticks, lib_wait, lib_wake, NULL};

static void log_hook(int level, const char *tag, const char *msg)
{
    if (s_host && s_host->log) {
        s_host->log(s_host->ctx, level, tag, msg);
    }
}

/* ---- API ------------------------------------------------------------------------------- */

bool simlib_panel_size(const char *panel, int *width, int *height, int *pitch_um)
{
    const hal_lcd_info_t *was = g_sim.panel;
    if (!sim_set_panel(panel ? panel : "ls044")) {
        return false;
    }
    const hal_lcd_info_t *p = g_sim.panel;
    g_sim.panel = was;
    *width = p->width;
    *height = p->height;
    *pitch_um = p->pitch_um;
    return true;
}

/* The device's own parts: this run's, not the last one's. */
static void set_parts(const simlib_options_t *opt)
{
    sim_part_set("none", true);
    sim_part_set("none", false);
    if ((opt->builtin && !sim_part_set(opt->builtin, true)) ||
        (opt->without && !sim_part_set(opt->without, false))) {
        LOG_W(TAG, "an unknown part in '%s' or '%s'", opt->builtin ? opt->builtin : "",
              opt->without ? opt->without : "");
    }
}

static void run_commands(const char *lines);

int simlib_run(const simlib_options_t *opt, const simlib_host_t *host)
{
    if (!opt || !opt->data_dir || !sim_set_panel(opt->panel ? opt->panel : "ls044")) {
        return 2;
    }
    s_host = host;
    g_sim_log_hook = log_hook;
    g_sim.headless = false;
    g_sim.data_dir = opt->data_dir;
    g_sim.lua_heap_kb = opt->lua_heap_kb;
    if (opt->device && !speed_set_device(opt->device)) {
        LOG_W(TAG, "no device '%s': as rev1", opt->device);
        speed_set_device("rev1");
    } else if (!opt->device) {
        speed_set_device("rev1");
    }
    g_sim.psram_mb = opt->psram_mb == 8 ? 8 : opt->psram_mb == 16 ? 16 : speed_device()->psram_mb;
    speed_set(opt->device_speed);
    set_parts(opt);
    g_sim.off = false;
    work_begin();
    clock_gettime(CLOCK_MONOTONIC, &s_start);
    /* Input queued before this call is kept (a quit sent while the thread starts must
     * not be lost); what a finished run left was dropped when it ended. */

    sim_prepare_storage(opt->clean, false);
    lua_rt_init();
    native_rt_init(); /* and native ones (pda_native.h) */
    pkg_set_scan_hook(pkgzip_install_dropped); /* .pda files copied to PDA/apps/ */
    pkg_scan();
    const char *app = opt->app && *opt->app ? opt->app : "launcher";
    if (!apps_find(app)) {
        LOG_W(TAG, "no app '%s': starting the launcher", app);
        app = "launcher";
    }
    run_commands(opt->commands);
    g_front = &s_front;
    sim_debug_attach(host);
    sim_run_os(app, opt->color);
    sim_debug_detach();
    work_end();
    g_front = NULL;
    pthread_mutex_lock(&s_quit_lock);
    sim_debug_reset(); /* with drop_queue: the old run's quit goes with its release */
    drop_queue();
    pthread_mutex_unlock(&s_quit_lock);
    g_sim_log_hook = NULL;
    shell_end();
    s_host = NULL;
    return 0;
}

/* The options' commands, before the first app: what it asks for at its start is ready. */
static void run_commands(const char *lines)
{
    while (lines && *lines) {
        const char *end = strchr(lines, '\n');
        size_t n = end ? (size_t)(end - lines) : strlen(lines);
        char line[1024];
        if (n < sizeof(line)) {
            memcpy(line, lines, n);
            line[n] = '\0';
            uint32_t wait_ms;
            if (line[0] && line[0] != '#') {
                script_command(line, &wait_ms);
            }
        }
        lines = end ? end + 1 : NULL;
    }
}

int simlib_run_script(const simlib_options_t *opt, const simlib_script_t *script,
                      const simlib_host_t *host)
{
    if (!opt || !opt->data_dir || !script || !script->path ||
        !sim_set_panel(opt->panel ? opt->panel : "ls044")) {
        return -1;
    }
    static char dir[1024]; /* the script's folder: the default for the pictures */
    snprintf(dir, sizeof(dir), "%s", script->path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = '\0';
    } else {
        snprintf(dir, sizeof(dir), ".");
    }
    s_host = host;
    g_sim_log_hook = host ? log_hook : NULL;
    g_sim.headless = true;
    g_sim.data_dir = opt->data_dir;
    g_sim.lua_heap_kb = opt->lua_heap_kb;
    if (!opt->device || !speed_set_device(opt->device)) {
        speed_set_device("rev1");
    }
    g_sim.psram_mb = opt->psram_mb == 8 ? 8 : opt->psram_mb == 16 ? 16 : speed_device()->psram_mb;
    speed_set(opt->device_speed);
    set_parts(opt);
    g_sim.ref_dir = script->ref_dir ? script->ref_dir : dir;
    g_sim.out_dir = script->out_dir ? script->out_dir : g_sim.ref_dir;
    g_sim.update_refs = script->update_refs;
    g_sim.script_path = script->path;
    g_sim.off = false;

    sim_prepare_storage(opt->clean, false);
    lua_rt_init();
    native_rt_init();
    pkg_set_scan_hook(pkgzip_install_dropped);
    pkg_scan();
    const char *app = opt->app && *opt->app ? opt->app : "launcher";
    if (!apps_find(app)) {
        LOG_W(TAG, "no app '%s': starting the launcher", app);
        app = "launcher";
    }
    if (!script_open(script->path)) {
        g_sim.headless = false;
        g_sim_log_hook = NULL;
        s_host = NULL;
        return -1;
    }
    run_commands(opt->commands);
    g_front = NULL; /* headless */
    if (s_host && s_host->work) {
        speed_count_instructions();
    }
    work_begin();
    sim_script_reset();
    int before = script_failures(); /* (counted for the process) */
    sim_run_os(app, opt->color);
    work_end();
    g_sim.headless = false;
    g_sim.script_path = NULL;
    g_sim_log_hook = NULL;
    s_host = NULL;
    return script_failures() - before;
}

void simlib_pen(simlib_pen_t what, int x, int y)
{
    push(IN_PEN, (int)what, x, y, NULL);
}

void simlib_key(simlib_key_t key, bool down)
{
    push(IN_KEY, (int)key, down, 0, NULL);
}

void simlib_command(const char *line)
{
    if (line) {
        push(IN_COMMAND, 0, 0, 0, line);
    }
}

static void shell_item(const in_item_t *it)
{
    if (!s_shell_on || !tsh_active()) { /* new, or the device's Terminal app closed it */
        s_shell_on = true;
        tsh_set_alloc(shell_alloc);
        tsh_start(&s_shell_io, it->a > 0 ? it->a : 40);
    } else if (it->a > 0) {
        tsh_set_cols(it->a);
    }
    if (it->text[0]) {
        tsh_input(it->text, (int)strlen(it->text));
    }
    evt_post_simple(EVT_NIL); /* let the loop redraw */
}

void simlib_shell(const char *bytes, int cols)
{
    push(IN_SHELL, cols, 0, 0, bytes ? bytes : "");
}

void simlib_set_color(bool color)
{
    push(IN_COLOR, color, 0, 0, NULL);
}

void simlib_quit(void)
{
    pthread_mutex_lock(&s_quit_lock);
    push(IN_QUIT, 0, 0, 0, NULL);
    sim_debug_release();
    pthread_mutex_unlock(&s_quit_lock);
}

/* ---- device speed ---- */

const char *simlib_devices(void)
{
    return speed_device_names();
}

bool simlib_set_speed(const char *device)
{
    char line[300];
    if (!device) {
        simlib_command("speed full");
        return true;
    }
    /* check it here, so the caller learns of a wrong name; the OS thread switches */
    speed_device_t was = *speed_device();
    bool ok = speed_set_device(device);
    if (ok) {
        speed_set_device(was.name[0] ? was.name : "rev1");
        snprintf(line, sizeof(line), "speed device %s", device);
        simlib_command(line);
    }
    return ok;
}

void simlib_speed_text(char *out, int cap)
{
    speed_describe(out, cap);
}
