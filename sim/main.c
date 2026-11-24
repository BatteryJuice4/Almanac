/* main.c — Almanac desktop simulator entry point. */
#include <errno.h>
#include <ftw.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "apps/apps.h"
#include "lua/lua_rt.h"
#include "os/pkg.h"
#include "fs_posix.h"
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
    fprintf(
        stderr,
        "usage: %s [options]\n"
        "  --headless            no window; virtual clock; exit when the script ends\n"
        "  --script FILE         run scripted input (see sim/README.md)\n"
        "  --screenshot FILE     save the screen as PNG on exit (F12 in the window)\n"
        "  --app NAME            first app to run (default launcher)\n"
        "  --color               start in color mode (default: the saved setting)\n"
        "  --zoom N              window scale, e.g. 1.5 (default: 2, or less to fit the screen)\n"
        "  --true-size           show the panel at its real physical size\n"
        "  --ppi N               your monitor's pixels per inch, for --true-size\n"
        "  --panel NAME          the screen: jdi027 (2.7\" color, default) or ls044 (4.4\" mono)\n"
        "  --ref-dir DIR         reference images for 'check' (default %s)\n"
        "  --out-dir DIR         where failing 'check' images go (default .)\n"
        "  --update-refs         'check' overwrites references instead of comparing\n"
        "  --data-dir DIR        simulated storage root (default sim-data)\n"
        "  --clean-data          empty the storage root first (fresh device)\n"
        "  --no-sd               start with no microSD card inserted\n"
        "  --sd-image FILE       /sd is a FAT disk image (made and formatted if missing)\n"
        "  --lua-heap KB         Lua app arena (default 2048 as on the device; max 2048)\n"
        "  --power-log FILE      log every simulated sleep/wake to FILE\n"
        "  -v, --verbose         debug logging\n",
        argv0, PDA_SIM_REF_DIR);
}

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

int main(int argc, char **argv)
{
    static const struct option opts[] = {
        {"headless", no_argument, 0, 'H'},
        {"script", required_argument, 0, 's'},
        {"screenshot", required_argument, 0, 'o'},
        {"app", required_argument, 0, 'a'},
        {"color", no_argument, 0, 'c'},
        {"zoom", required_argument, 0, 'z'},
        {"true-size", no_argument, 0, 'T'},
        {"ppi", required_argument, 0, 'P'},
        {"panel", required_argument, 0, 'N'},
        {"ref-dir", required_argument, 0, 'r'},
        {"out-dir", required_argument, 0, 'O'},
        {"update-refs", no_argument, 0, 'U'},
        {"data-dir", required_argument, 0, 'd'},
        {"power-log", required_argument, 0, 'p'},
        {"clean-data", no_argument, 0, 'C'},
        {"no-sd", no_argument, 0, 'S'},
        {"sd-image", required_argument, 0, 'I'},
        {"lua-heap", required_argument, 0, 'L'},
        {"verbose", no_argument, 0, 'v'},
        {"help", no_argument, 0, 'h'},
        {0, 0, 0, 0},
    };
    bool start_color = false;
    bool clean_data = false, no_sd = false;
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
            g_sim.zoom = (float)atof(optarg);
            if (g_sim.zoom < 0.5f || g_sim.zoom > 8) {
                fprintf(stderr, "--zoom: use a number from 0.5 to 8 (e.g. 1.5)\n");
                return 2;
            }
            break;
        case 'T':
            g_sim.true_size = true;
            break;
        case 'P':
            g_sim.ppi = (float)atof(optarg);
            if (g_sim.ppi < 50 || g_sim.ppi > 600) {
                fprintf(stderr, "--ppi: use your monitor's pixels per inch, e.g. 135\n");
                return 2;
            }
            break;
        case 'N':
            if (!sim_set_panel(optarg)) {
                fprintf(stderr, "--panel: one of %s\n", sim_panel_names());
                return 2;
            }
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
        case 'C':
            clean_data = true;
            break;
        case 'S':
            no_sd = true;
            break;
        case 'I':
            fs_posix_set_sd_image(optarg);
            break;
        case 'L':
            g_sim.lua_heap_kb = (unsigned)atoi(optarg);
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

    /* Simulated storage: internal flash and microSD map to folders. The card counts as
     * inserted while its folder exists. */
    char path[1024];
    make_dir(g_sim.data_dir);
    if (clean_data) {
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

    lua_rt_init(); /* installed apps can be started with --app too */
    pkg_scan();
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

    do {
        g_sim.restart = false;
        sim_wifi_reset(); /* a restarted device starts with the radio unpowered */
        os_init();
        apps_setup();
        const char *resume = os_resume(); /* woke from being off: its app and alarms */
        if (resume && apps_find(resume)) {
            first = apps_find(resume);
        }
        if (start_color) {
            ui_theme_set_color(true); /* not saved: a command-line override */
        }
        os_run(first);
        if (g_sim.restart) {
            LOG_I(TAG, "restarting (reboot, power cut or waking up)");
            first = os_home();
        }
    } while (g_sim.restart);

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
