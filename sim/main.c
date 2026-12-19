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
#include "os/tr.h"
#include "os/native_rt.h"
#include "os/pkg.h"
#include "os/pkgzip.h"
#include "fs_posix.h"
#include "net_sim.h"
#include "os/os.h"
#include "phone_sim.h"
#include "sim.h"
#include "speed.h"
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
        "  --panel NAME          the screen: ls044 (4.4\" mono, default), jdi027 (2.7\" color),\n"
        "                        or a size such as 320x480 (320x480c: color)\n"
        "  --ref-dir DIR         reference images for 'check' (default %s)\n"
        "  --out-dir DIR         where failing 'check' images go (default .)\n"
        "  --update-refs         'check' overwrites references instead of comparing\n"
        "  --data-dir DIR        simulated storage root (default sim-data)\n"
        "  --clean-data          empty the storage root first (fresh device)\n"
        "  --welcome             a fresh device starts with the welcome in headless mode too\n"
        "  --no-sd               start with no microSD card inserted\n"
        "  --sd-image FILE       /sd is a FAT disk image (made and formatted if missing)\n"
        "  --lua-heap KB         Lua app arena (default: as --psram's board; max 3072)\n"
        "  --repeat-random       the same \"random\" numbers each run (tests of keys and codes)\n"
        "  --builtin gps,camera  parts built into the device (names as `exp insert`)\n"
        "  --without nfc,light   features the device does not have (docs/porting.md)\n"
        "  --link-port PORT      Wi-Fi sync (Almanac Desktop) on 127.0.0.1:PORT too while the\n"
        "                        device listens (Settings > Desktop Sync on, Wi-Fi joined)\n"
        "  --psram 8|16          PSRAM areas of the 8 MB test board or the 16 MB Rev 1\n"
        "                        (default 16, or $PDA_SIM_PSRAM; hal/psram_sizes.h)\n"
        "  --device NAME|FILE    the device to be like: rev1 (default), rev0, picoplus2w, pc,\n"
        "                        or a profile file (docs/speed.md); sets --psram too;\n"
        "                        phone: the flip phone, its keys and screens (docs/phone.md)\n"
        "  --speed device|full   run at the device's speed, or as fast as this PC (default;\n"
        "                        F9 in the window switches)\n"
        "  --power-log FILE      log every simulated sleep/wake to FILE\n"
        "  --work-log FILE       log what each piece of work costs on the device to FILE\n"
        "                        (docs/speed.md; tools/worklog.py sums it up)\n"
        "  -v, --verbose         debug logging\n",
        argv0, PDA_SIM_REF_DIR);
}

/* --work-log: one line for each time the OS worked and waits again. */
static FILE *s_work_log;

static void log_work(void)
{
    speed_work_t w;
    speed_take_work(&w);
    const os_app_t *app = os_current_app();
    fprintf(s_work_log, "%d\t%s\t%.3f\t%.1f\t%.1f\t%.1f\t%d\n", script_line(), app ? app->name : "-",
            w.cpu_ms, w.kinstr, w.lcd_ms, w.storage_ms, w.flushes);
}

/* PDA_TR_LOG=FILE: adds each text shown to FILE once a run, "F" a constant, "R" from RAM (for
 * tools/trconv.py --missing). */
static FILE *s_tr_file;

static void tr_seen(const char *t, bool fixed)
{
    static uint32_t seen[8192];
    uint32_t h = 2166136261u;
    for (const char *p = t; *p; p++) {
        h = (h ^ (uint8_t)*p) * 16777619u;
    }
    unsigned i = h % 8192;
    for (unsigned k = 0; seen[i] && k < 8192; k++, i = (i + 1) % 8192) {
        if (seen[i] == h) {
            return;
        }
    }
    seen[i] = h;
    fprintf(s_tr_file, "%c\t", fixed ? 'F' : 'R');
    for (; *t; t++) {
        *t == '\n' ? fputs("\\n", s_tr_file) : fputc(*t, s_tr_file);
    }
    fputc('\n', s_tr_file);
}

static void tr_log_open(const char *path)
{
    s_tr_file = path ? fopen(path, "a") : NULL;
    tr_log = s_tr_file ? tr_seen : NULL;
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
        {"work-log", required_argument, 0, 'w'},
        {"clean-data", no_argument, 0, 'C'},
        {"welcome", no_argument, 0, 'f'},
        {"no-sd", no_argument, 0, 'S'},
        {"sd-image", required_argument, 0, 'I'},
        {"lua-heap", required_argument, 0, 'L'},
        {"repeat-random", no_argument, 0, 'Q'},
        {"psram", required_argument, 0, 'M'},
        {"link-port", required_argument, 0, 'K'},
        {"device", required_argument, 0, 'D'},
        {"speed", required_argument, 0, 'E'},
        {"builtin", required_argument, 0, 'B'},
        {"without", required_argument, 0, 'W'},
        {"verbose", no_argument, 0, 'v'},
        {"help", no_argument, 0, 'h'},
        {0, 0, 0, 0},
    };
    bool start_color = false;
    bool psram_given = false, device_given = false, device_speed = false;
    bool clean_data = false, no_sd = false;
    const char *app_name = "launcher";
    const char *power_log_path = NULL, *work_log_path = NULL;
    g_sim.ref_dir = PDA_SIM_REF_DIR;
    g_sim.out_dir = ".";
    g_sim.data_dir = "sim-data";

    int c;
    tr_log_open(getenv("PDA_TR_LOG"));
    const char *ps = getenv("PDA_SIM_PSRAM");
    g_sim.psram_mb = ps && atoi(ps) == 8 ? 8 : 16;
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
        case 'w':
            work_log_path = optarg;
            break;
        case 'f':
            g_sim.welcome = true;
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
        case 'Q':
            g_sim.repeat_random = true;
            break;
        case 'K':
            net_sim_listen_real(atoi(optarg));
            break;
        case 'M':
            g_sim.psram_mb = atoi(optarg) == 8 ? 8 : 16;
            psram_given = true;
            break;
        case 'D':
            if (!speed_set_device(optarg)) {
                fprintf(stderr, "--device: one of %s, or a profile file\n", speed_device_names());
                return 2;
            }
            if (!strcmp(optarg, "phone")) {
                sim_phone_use(); /* its screen, keys and parts too */
            }
            device_given = true;
            break;
        case 'E':
            if (strcmp(optarg, "device") && strcmp(optarg, "full")) {
                fprintf(stderr, "--speed: device or full\n");
                return 2;
            }
            device_speed = !strcmp(optarg, "device");
            break;
        case 'B':
        case 'W':
            if (!sim_part_set(optarg, c == 'B')) {
                fprintf(stderr, "--builtin: gps, camera, audio, mesh, cellular, env, thermal, "
                                "fingerprint, keyboard; --without: a feature (docs/porting.md)\n");
                return 2;
            }
            break;
        case 'v':
            g_sim.verbose = true;
            break;
        default:
            usage(argv[0]);
            return c == 'h' ? 0 : 2;
        }
    }

    if (device_given && !psram_given) {
        g_sim.psram_mb = speed_device()->psram_mb;
    }
    if (device_speed) {
        speed_set(true);
    }

    if (power_log_path) {
        g_sim.power_log = fopen(power_log_path, "w");
        if (!g_sim.power_log) {
            LOG_E(TAG, "cannot open power log %s", power_log_path);
            return 2;
        }
    }

    if (work_log_path) {
        s_work_log = fopen(work_log_path, "w");
        if (!s_work_log) {
            LOG_E(TAG, "cannot open work log %s", work_log_path);
            return 2;
        }
        speed_watch(true);
        speed_count_instructions();
        g_sim_work_hook = log_work;
    }

    sim_prepare_storage(clean_data, no_sd);

    lua_rt_init(); /* installed apps can be started with --app too */
    native_rt_init(); /* and native ones (pda_native.h) */
    pkg_set_scan_hook(pkgzip_install_dropped); /* .pda files copied to PDA/apps/ */
    pkg_scan();
    if (!apps_find(app_name)) {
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

    g_sim.welcome = g_sim.welcome || (!g_sim.headless && strcmp(app_name, "launcher") == 0);
    sim_run_os(app_name, start_color);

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
    if (s_work_log) {
        fclose(s_work_log);
    }
    return rc;
}
