/*
 * simlib.h — the Almanac simulator as a library, for programs that embed it (Almanac
 * Studio). The same OS, apps and Lua runtime as pda-sim and the device, with the panel
 * handed to the host instead of an SDL window.
 *
 * Threads: simlib_run() runs the OS on the calling thread until it quits; call it from a
 * worker thread. Every other function may be called from any thread: input is queued and
 * handled on the OS thread. The host's callbacks run on the OS thread.
 *
 * One simulated device per process (the OS has global state); simlib_run() may be called
 * again after it returns, to start the device again.
 */
#ifndef SIMLIB_H
#define SIMLIB_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *data_dir; /* storage root: flash/ and sd/ inside (made if missing) */
    const char *panel;    /* "ls044" (default), "jdi027", "ls032" */
    const char *app;      /* first app: a built-in name or an installed package's id
                             (default "launcher") */
    bool color;           /* start in color mode (not saved) */
    bool clean;           /* empty data_dir first: a fresh device */
    unsigned lua_heap_kb; /* Lua arena, 0 = as the board's (psram_mb) */
    int psram_mb;         /* 8 or 16 (default, Rev 1): the board's PSRAM areas; 0 with
                             a device: the device's */
    const char *device;   /* the device to be like (simlib_devices(), or a profile file;
                             NULL: "rev1") */
    bool device_speed;    /* start at the device's speed (simlib_set_speed) */
    const char *builtin;  /* parts built into the device, as --builtin: "gps,camera"
                             (NULL: none; docs/porting.md) */
    const char *without;  /* features it does not have, as --without: "nfc,light" */
    const char *commands; /* script commands, one a line, run before the first app starts
                             ("web pretend ...", "wifi join ..."); NULL: none */
} simlib_options_t;

typedef struct simlib_stop simlib_stop_t;
typedef struct simlib_moment simlib_moment_t;

/* ---- What the device's work costs (simlib_host_t.work) ---- */
typedef enum {
    SIMLIB_WHY_OTHER,    /* a timer, a message, the OS's own chores */
    SIMLIB_WHY_START,    /* the app started (the last one's stop() included) */
    SIMLIB_WHY_PEN_DOWN,
    SIMLIB_WHY_PEN_MOVE,
    SIMLIB_WHY_PEN_UP,   /* a tap: most controls act when the pen lifts */
    SIMLIB_WHY_KEY,
    SIMLIB_WHY_COMMAND,  /* simlib_command() */
} simlib_why_t;
typedef enum { SIMLIB_APP_BUILTIN, SIMLIB_APP_LUA, SIMLIB_APP_NATIVE } simlib_app_kind_t;
typedef struct {
    unsigned used, peak, size; /* bytes; peak since the app started */
} simlib_mem_t;
typedef struct simlib_work {
    const char *app; /* its name or package id */
    simlib_app_kind_t kind;
    simlib_why_t why;
    /* The device's milliseconds (simlib_options_t.device, else rev1), also while running
     * at this computer's speed: the processor, the display's bus, the card and flash. */
    double cpu_ms, lcd_ms, storage_ms;
    double host_ms; /* the processor's part on this computer */
    int draws;      /* how often the display was updated */
    simlib_mem_t lua;  /* the Lua arena (size 0: not a Lua app) */
    simlib_mem_t heap; /* the app heap: pda_malloc, pictures, built-in apps' records. A
                          native app's own code is there too on the device, not here */
    int line;       /* simlib_run_script(): the script's line (0: the app's start) */
    double kinstr;  /* simlib_run_script(), on Linux: thousands of this computer's
                       instructions, nearly the same each run, unlike times; else 0 */
    /* What draws current besides the work (Studio's battery estimate), as it is now: */
    bool keeps_awake;      /* the app asked to stay awake (pda_stay_awake): no auto-off */
    bool wifi, bluetooth;  /* the radios on (Settings, not airplane mode) */
    bool background;       /* a background run, the screen off */
    int light;             /* the front light, 0-100 */
    unsigned net_requests; /* card apps' web requests since the start */
    /* A game's frames (pda_game_frames, revision 66): what it asked for and how many came in
     * the last second, as counted on this computer (slowed by the game tools too). 0: off */
    int fps_asked, fps;
} simlib_work_t;
typedef struct {
    void *ctx;
    /* The panel changed: rgb is width x height pixels, 0xRRGGBB. Copy it; it is only
     * valid during the call. */
    void (*frame)(void *ctx, const uint32_t *rgb, int width, int height);
    /* A log line (level 0 debug .. 3 error), e.g. tag "lua": "myapp: hello" from print(),
     * or "myapp stopped: myapp/main.lua:12: ..." when an app fails. */
    void (*log)(void *ctx, int level, const char *tag, const char *msg);
    /* The app stopped in the debugger (a breakpoint, a step, a pause): called on the OS
     * thread, which then waits until simlib_debug() lets it go on. `stop` is valid during
     * the call only. NULL: no debugger (breakpoints are ignored). */
    void (*paused)(void *ctx, const simlib_stop_t *stop);
    /* Text from the device's command line (simlib_shell), for a terminal emulator
     * ("\r\n" line ends, VT100 sequences); called on the OS thread. */
    void (*shell_out)(void *ctx, const char *s, int n);
    /* The device did some work and waits again: how long it takes on the device, and the
     * app's memory after it. Called on the OS thread; `work` is valid during the call
     * only. NULL: nothing is measured. */
    void (*work)(void *ctx, const simlib_work_t *work);
    /* A Lua app was called and the device waits again: what was called and what the app's
     * variables are now, for looking back later. Called on the OS thread, after the frame()
     * of what it drew; valid during the call only. NULL: not looked at. */
    void (*moment)(void *ctx, const simlib_moment_t *moment);
} simlib_host_t;

/* Runs the device until simlib_quit(). Returns 0, or 2 if the options are bad. */
int simlib_run(const simlib_options_t *opt, const simlib_host_t *host);

/* The panel's size in pixels and its pixel pitch in micrometres (for the options' panel;
 * valid before simlib_run). False if there is no such panel. */
bool simlib_panel_size(const char *panel, int *width, int *height, int *pitch_um);

typedef enum { SIMLIB_PEN_DOWN, SIMLIB_PEN_MOVE, SIMLIB_PEN_UP } simlib_pen_t;
void simlib_pen(simlib_pen_t what, int x, int y); /* panel pixels */

typedef enum {
    SIMLIB_KEY_POWER,
    SIMLIB_KEY_APP1,
    SIMLIB_KEY_APP2,
    SIMLIB_KEY_APP3,
    SIMLIB_KEY_APP4,
    SIMLIB_KEY_UP,
    SIMLIB_KEY_DOWN,
    SIMLIB_KEY_LEFT,
    SIMLIB_KEY_RIGHT,
    SIMLIB_KEY_HOME,
    SIMLIB_KEY_MENU,
    SIMLIB_KEY_CALC,
    SIMLIB_KEY_FIND,
} simlib_key_t;
void simlib_key(simlib_key_t key, bool down);

/* Runs one simulator script command (sim/README.md: "settime 2026-11-26T09:00",
 * "power battery 3600", "power source usb", "nfc tag ntag213", ...). */
void simlib_command(const char *line);

/* The device's own command line (the Terminal app's local shell, docs/terminal.md) for a
 * host's terminal tab: cols > 0 with no bytes starts it (or tells it the width), bytes
 * are the keys' (vt_key's) bytes; its text comes back through host->shell_out. Its memory
 * is the host's, not an app's, so it lasts until the run ends; the device's own Terminal
 * app shares the session while it is open. */
void simlib_shell(const char *bytes, int cols);

/* A test script (sim/README.md "Scripts"), run as `pda-sim --headless --script` runs one:
 * no window, the virtual clock, and back when the script ends. */
typedef struct {
    const char *path;    /* the script; copydir looks next to it first */
    const char *ref_dir; /* `check`'s pictures (default: the script's folder) */
    const char *out_dir; /* where a failed `check` writes <name>.actual.png (default ref_dir) */
    bool update_refs;    /* `check` saves the screen as the picture instead */
} simlib_script_t;

/* Runs `script` on the device `opt` describes (opt->app first, as simlib_run) and returns
 * how many checks failed (each also written to stderr as "script:line: why"), or -1 if
 * it couldn't start. host may be NULL, else gets frames and log lines as with
 * simlib_run. */
int simlib_run_script(const simlib_options_t *opt, const simlib_script_t *script,
                      const simlib_host_t *host);

/* ---- Running at a device's speed (sim/speed.h, docs/speed.md) ------------------------
 * The app's work is stretched by how much slower the device's processor is than this
 * computer, and the display and storage take the device's time. */
/* The built-in devices' names, comma-separated. */
const char *simlib_devices(void);
/* At `device`'s speed (a name or a profile file), or as fast as this computer (NULL).
 * False if there is no such device. Any thread; takes effect on the OS thread. */
bool simlib_set_speed(const char *device);
/* A line about it: "rev1: 27.4x slower than this PC (estimate); 340 ms busy here =
 * 9.3 s on the device", or "...: off". */
void simlib_speed_text(char *out, int cap);

/* ---- Signing (sim/ed25519_sign.c) ------------------------------------------------------
 * Ed25519 (RFC 8032) from a 32-byte seed, for a host's own throwaway keys: a signed app list
 * the device's Store accepts (Studio's Store page preview). Not constant-time; never for keys
 * that matter. */
void simlib_sign_key(const uint8_t seed[32], uint8_t pub[32]);
void simlib_sign(const uint8_t seed[32], const void *msg, size_t len, uint8_t sig[64]);

/* Switches black-and-white / color, as the user's setting would (not saved). */
void simlib_set_color(bool color);

/* Stops the device: the running app's stop() runs, then simlib_run() returns. */
void simlib_quit(void); /* also lets a paused app go on */

/* ---- Debugging Lua apps ------------------------------------------------------------------
 * Breakpoints are "<id>/<file>.lua" and a line, as the device names package files in
 * errors. They may be set before simlib_run() and at any time from any thread. When the
 * app reaches one, host->paused() gets the call stack and each frame's variables. */
void simlib_break(const char *file, int line, bool on);
void simlib_break_clear(void);

typedef enum {
    SIMLIB_DEBUG_CONTINUE,  /* run to the next breakpoint */
    SIMLIB_DEBUG_STEP_IN,   /* the next line, into called functions */
    SIMLIB_DEBUG_STEP_OVER, /* the next line in this function (or its caller) */
    SIMLIB_DEBUG_STEP_OUT,  /* the next line back in the caller */
    SIMLIB_DEBUG_PAUSE,     /* stop at the next line the app runs (while it runs) */
} simlib_debug_t;
void simlib_debug(simlib_debug_t what);

typedef struct {
    const char *name;
    const char *value; /* as text: 42, "text", {x = 1, y = 2}, function, ... */
    bool upvalue;      /* a variable of an enclosing function (or the file) */
} simlib_var_t;

typedef struct {
    const char *function; /* "app.start", "draw", "main chunk", "?" */
    const char *file;     /* "<id>/main.lua", or "[C]" for a built-in function */
    int line;             /* 0 if not known */
    int nvars;
    const simlib_var_t *vars;
} simlib_frame_t;

/* See simlib_host_t.moment. */
struct simlib_moment {
    const char *app;   /* its package id */
    const char *calls; /* "app.control(1, true), app.draw()"; the same call again and again
                          once, with its last arguments ("app.pen_move(60, 61) x5") */
    /* The app's variables: what its functions share (the file's locals), what it put into
     * its app table ("app.count") and its globals. Functions and modules are left out. */
    int nvars;
    const simlib_var_t *vars;
};

struct simlib_stop {
    const char *reason; /* "breakpoint", "step", "pause" */
    int nframes;        /* frames[0] is where the app stopped */
    const simlib_frame_t *frames;
};

#ifdef __cplusplus
}
#endif

#endif /* SIMLIB_H */
