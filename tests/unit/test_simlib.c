/* test_simlib.c — the simulator as a library (sim/simlib.h): the device runs on a worker
 * thread, frames and log lines reach the host, input and script commands reach the
 * device, it quits, and it can be started again. */
#include <pthread.h>
#include <stdio.h>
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

static simlib_options_t s_opt;
static const simlib_host_t s_host = {NULL, on_frame, on_log};
static int s_rc = -1;

static void *run(void *arg)
{
    (void)arg;
    s_rc = simlib_run(&s_opt, &s_host);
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
    TEST_MAIN_END();
}
