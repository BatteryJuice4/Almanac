/* main.c — Pico PDA desktop simulator entry point. */
#include <errno.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "apps/apps.h"
#include "os/os.h"
#include "sim.h"
#include "ui/fb.h"
#include "ui/theme.h"

#define TAG "sim"

#ifndef PDA_SIM_REF_DIR
#define PDA_SIM_REF_DIR "tests/ui/ref"
#endif

static void usage(const char *argv0)
{
    fprintf(stderr,
            "usage: %s [options]\n"
            "  --headless            no window; virtual clock; exit when the script ends\n"
            "  --script FILE         run scripted input (see sim/README.md)\n"
            "  --screenshot FILE     save the screen as PNG on exit (F12 in the window)\n"
            "  --app NAME            first app to run (default launcher)\n"
            "  --color               start in color mode (default mono)\n"
            "  --zoom N              window scale factor (default 2)\n"
            "  --ref-dir DIR         reference images for 'check' (default %s)\n"
            "  --out-dir DIR         where failing 'check' images go (default .)\n"
            "  --update-refs         'check' overwrites references instead of comparing\n"
            "  --data-dir DIR        simulated storage root (default sim-data)\n"
            "  --power-log FILE      log every simulated sleep/wake to FILE\n"
            "  -v, --verbose         debug logging\n",
            argv0, PDA_SIM_REF_DIR);
}

static void make_dir(const char *path)
{
    if (mkdir(path, 0755) != 0 && errno != EEXIST) {
        LOG_W(TAG, "cannot create %s", path);
    }
}

int main(int argc, char **argv)
{
    static const struct option opts[] = {
        {"headless", no_argument, 0, 'H'},
        {"script", required_argument, 0, 's'},
        {"screenshot", required_argument, 0, 'o'},
        {"app", required_argument, 0, 'a'},
        {"color", no_argument, 0, 'c'},
        {"zoom", required_argument, 0, 'z'},
        {"ref-dir", required_argument, 0, 'r'},
        {"out-dir", required_argument, 0, 'O'},
        {"update-refs", no_argument, 0, 'U'},
        {"data-dir", required_argument, 0, 'd'},
        {"power-log", required_argument, 0, 'p'},
        {"verbose", no_argument, 0, 'v'},
        {"help", no_argument, 0, 'h'},
        {0, 0, 0, 0},
    };
    bool start_color = false;
    const char *app_name = "launcher";
    const char *power_log_path = NULL;
    g_sim.ref_dir = PDA_SIM_REF_DIR;
    g_sim.out_dir = ".";
    g_sim.data_dir = "sim-data";

    int c;
    while ((c = getopt_long(argc, argv, "vh", opts, NULL)) != -1) {
        switch (c) {
        case 'H':
            g_sim.headless = true;
            break;
        case 's':
            g_sim.script_path = optarg;
            break;
        case 'o':
            g_sim.screenshot_path = optarg;
            break;
        case 'a':
            app_name = optarg;
            break;
        case 'c':
            start_color = true;
            break;
        case 'z':
            g_sim.zoom = atoi(optarg) > 0 ? atoi(optarg) : 1;
            break;
        case 'r':
            g_sim.ref_dir = optarg;
            break;
        case 'O':
            g_sim.out_dir = optarg;
            break;
        case 'U':
            g_sim.update_refs = true;
            break;
        case 'd':
            g_sim.data_dir = optarg;
            break;
        case 'p':
            power_log_path = optarg;
            break;
        case 'v':
            g_sim.verbose = true;
            break;
        default:
            usage(argv[0]);
            return c == 'h' ? 0 : 2;
        }
    }

    if (power_log_path) {
        g_sim.power_log = fopen(power_log_path, "w");
        if (!g_sim.power_log) {
            LOG_E(TAG, "cannot open power log %s", power_log_path);
            return 2;
        }
    }

    /* Simulated storage: internal flash and microSD map to folders. */
    char path[1024];
    make_dir(g_sim.data_dir);
    snprintf(path, sizeof(path), "%s/flash", g_sim.data_dir);
    make_dir(path);
    snprintf(path, sizeof(path), "%s/sd", g_sim.data_dir);
    make_dir(path);

    const os_app_t *first = apps_find(app_name);
    if (!first) {
        LOG_E(TAG, "unknown app '%s'", app_name);
        return 2;
    }
    if (g_sim.script_path && !script_open(g_sim.script_path)) {
        return 2;
    }
    if (g_sim.headless && !g_sim.script_path) {
        LOG_W(TAG, "headless without --script: drawing the first frame and exiting");
    }
    if (!g_sim.headless && !sim_window_open()) {
        return 1;
    }

    os_init();
    apps_setup();
    ui_theme_set_color(start_color);
    os_run(first);

    int rc = 0;
    if (g_sim.screenshot_path && !sim_screenshot(g_sim.screenshot_path)) {
        rc = 1;
    }
    if (script_failures()) {
        LOG_E(TAG, "%d script failure(s)", script_failures());
        rc = 1;
    }
    if (evt_overflows()) {
        LOG_W(TAG, "event queue overflowed %u time(s)", evt_overflows());
    }
    sim_window_close();
    if (g_sim.power_log) {
        fclose(g_sim.power_log);
    }
    return rc;
}
