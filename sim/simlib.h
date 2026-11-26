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
    unsigned lua_heap_kb; /* Lua arena, default 2048 (as on the device) */
} simlib_options_t;

typedef struct {
    void *ctx;
    /* The panel changed: rgb is width x height pixels, 0xRRGGBB. Copy it; it is only
     * valid during the call. */
    void (*frame)(void *ctx, const uint32_t *rgb, int width, int height);
    /* A log line (level 0 debug .. 3 error), e.g. tag "lua": "myapp: hello" from print(),
     * or "myapp stopped: myapp/main.lua:12: ..." when an app fails. */
    void (*log)(void *ctx, int level, const char *tag, const char *msg);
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

/* Switches black-and-white / color, as the user's setting would (not saved). */
void simlib_set_color(bool color);

/* Stops the device: the running app's stop() runs, then simlib_run() returns. */
void simlib_quit(void);

#ifdef __cplusplus
}
#endif

#endif /* SIMLIB_H */
