/*
 * boot.c — starting the OS in the simulator, shared by pda-sim (main.c) and the embedding
 * library (simlib.c): the storage folders, and the boot loop that restarts the OS the
 * way the device does after a reboot or waking up.
 */
#define _XOPEN_SOURCE 700 /* nftw */
#include <errno.h>
#include <ftw.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include "host_win.h"
#endif

#include "apps/apps.h"
#include "apps/welcome/welcome.h"
#include "fs_posix.h"
#include "os/evt.h"
#include "os/words.h"
#include "os/os.h"
#include "sim.h"
#include "speed.h"
#include "ui/theme.h"

#define TAG "sim"

/* mkdir -p */
static void make_dir(const char *path)
{
    char p[1024];
    snprintf(p, sizeof(p), "%s", path);
    for (char *s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) {
        *s = '\0';
        mkdir(p, 0755);
        *s = '/';
    }
    if (mkdir(p, 0755) != 0 && errno != EEXIST) {
        LOG_W(TAG, "cannot create %s", path);
    }
}

static int rm_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st;
    (void)flag;
    if (ftw->level > 0 && remove(path) != 0) {
        LOG_W(TAG, "cannot remove %s", path);
    }
    return 0;
}

void sim_prepare_storage(bool clean, bool no_sd)
{
    /* Simulated storage: internal flash and microSD map to folders. The card counts as
     * inserted while its folder exists. */
    char path[1024];
    make_dir(g_sim.data_dir);
    if (clean) {
        nftw(g_sim.data_dir, rm_entry, 16, FTW_DEPTH | FTW_PHYS);
    }
    snprintf(path, sizeof(path), "%s/sd", g_sim.data_dir);
    if (no_sd) {
        nftw(path, rm_entry, 16, FTW_DEPTH | FTW_PHYS);
        remove(path);
    } else {
        make_dir(path);
    }
    fs_posix_set_root(g_sim.data_dir);
}

/* g_sim.start_commands, once, with the OS up and before the first app: what the app asks for
 * at its start is ready (Wi-Fi joined, web pretend answers). */
static void run_start_commands(void)
{
    const char *lines = g_sim.start_commands;
    g_sim.start_commands = NULL;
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
    /* the radio's news handled now (it joins the network), the rest left for the app */
    evt_t keep[32], e;
    int kept = 0;
    for (int i = 0; i < 256 && evt_poll(&e); i++) {
        if (e.type == EVT_WIFI || e.type == EVT_NET) {
            os_sys_handle(&e);
        } else if (kept < 32) {
            keep[kept++] = e;
        }
    }
    for (int i = 0; i < kept; i++) {
        evt_post(&keep[i]);
    }
}

void sim_run_os(const char *app_name, bool start_color)
{
    const os_app_t *first = apps_find(app_name);
    if (!first) {
        first = apps_find("launcher");
    }
    do {
        g_sim.restart = false;
        sim_wifi_reset(); /* a restarted device starts with the radio unpowered */
        sim_fw_boot();    /* the firmware slots: a new version on trial, or back to the old */
        words_builtin_install();
        sim_parts_boot(); /* the built-in parts this start has */
        os_init();
        apps_setup();
        const char *resume = os_resume(); /* woke from being off: its app and alarms */
        if (resume && apps_find(resume)) {
            first = apps_find(resume);
        } else if (g_sim.welcome && welcome_needed()) {
            first = &welcome_app;
        }
        if (start_color) {
            ui_theme_set_color(true); /* not saved: a command-line override */
        }
        run_start_commands();
        speed_work_t boot;
        speed_sync();
        speed_take_work(&boot); /* starting the OS is not the first app's work */
        os_run(first);
        if (g_sim.restart) {
            LOG_I(TAG, "restarting (reboot, power cut or waking up)");
            first = os_home();
        }
    } while (g_sim.restart);
}
