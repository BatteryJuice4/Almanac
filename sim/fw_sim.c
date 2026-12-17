/*
 * fw_sim.c — the simulator's two firmware slots (hal.h "Firmware updates over Wi-Fi").
 *
 * The other slot is the file fwslot.bin in the data folder; what runs and the trial are in
 * fw.txt beside it. The simulator can't run another program, so an image it starts is only
 * a name: a simulated image begins with the line
 *     ALMANAC-SIM build=N version=TEXT
 * (tools/mkfwu.py --sim) and that is what runs after the restart. Like the boot ROM:
 *   - hal_fw_start() restarts into it on trial;
 *   - a trial start not kept by the next restart goes back to the old version;
 *   - script `fw fail` makes the next trial crash at once (back to the old one);
 *   - an image without that line doesn't start (the old one does);
 *   - keeping a version leaves the old one in the other slot, bought (the line ends " bought"),
 *     and at a normal start a bought image with a higher build is chosen, as the boot ROM
 *     chooses the higher version: so a kept downgrade must erase the newer one (os/fwupd.c).
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "sim.h"

#define TAG       "fw"
#define SLOT_SIZE (7672u * 1024u) /* as the device's (firmware/port/rp2350/partitions.json) */

typedef struct {
    uint32_t build, old_build;
    char version[48], old_version[48];
    bool trial, pending, fail;
} fw_state_t;

static fw_state_t s_fw;
static bool s_loaded;

static void path(char *out, size_t cap, const char *name)
{
    snprintf(out, cap, "%s/%s", g_sim.data_dir ? g_sim.data_dir : "sim-data", name);
}

static void save(void)
{
    char p[512];
    path(p, sizeof(p), "fw.txt");
    FILE *f = fopen(p, "w");
    if (!f) {
        return;
    }
    fprintf(f, "build %u\nversion %s\nold_build %u\nold_version %s\ntrial %d\npending %d\nfail %d\n",
            (unsigned)s_fw.build, s_fw.version, (unsigned)s_fw.old_build, s_fw.old_version,
            s_fw.trial, s_fw.pending, s_fw.fail);
    fclose(f);
}

static void load(void)
{
    char p[512], line[128];
    s_loaded = true;
    memset(&s_fw, 0, sizeof(s_fw));
    s_fw.build = 1;
    snprintf(s_fw.version, sizeof(s_fw.version), "simulator");
    path(p, sizeof(p), "fw.txt");
    FILE *f = fopen(p, "r");
    if (!f) {
        return;
    }
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = '\0';
        char *v = strchr(line, ' ');
        if (!v) {
            continue;
        }
        *v++ = '\0';
        if (!strcmp(line, "build")) {
            s_fw.build = (uint32_t)strtoul(v, NULL, 10);
        } else if (!strcmp(line, "version")) {
            snprintf(s_fw.version, sizeof(s_fw.version), "%s", v);
        } else if (!strcmp(line, "old_build")) {
            s_fw.old_build = (uint32_t)strtoul(v, NULL, 10);
        } else if (!strcmp(line, "old_version")) {
            snprintf(s_fw.old_version, sizeof(s_fw.old_version), "%s", v);
        } else if (!strcmp(line, "trial")) {
            s_fw.trial = atoi(v) != 0;
        } else if (!strcmp(line, "pending")) {
            s_fw.pending = atoi(v) != 0;
        } else if (!strcmp(line, "fail")) {
            s_fw.fail = atoi(v) != 0;
        }
    }
    fclose(f);
}

static fw_state_t *st(void)
{
    if (!s_loaded) {
        load();
    }
    return &s_fw;
}

static void go_back(const char *why)
{
    LOG_W(TAG, "%s: back to %s", why, s_fw.old_version);
    s_fw.build = s_fw.old_build;
    snprintf(s_fw.version, sizeof(s_fw.version), "%s", s_fw.old_version);
    s_fw.trial = false;
}

/* The other slot's image: false if there is none. */
static bool other_image(unsigned *build, char *version, bool *bought)
{
    char head[128] = "";
    hal_fw_read(0, head, sizeof(head) - 1);
    head[sizeof(head) - 1] = '\0';
    if (sscanf(head, "ALMANAC-SIM build=%u version=%47[^\n]", build, version) != 2) {
        return false;
    }
    size_t n = strlen(version);
    *bought = n > 7 && !strcmp(version + n - 7, " bought");
    if (*bought) {
        version[n - 7] = '\0';
    }
    return true;
}

void sim_fw_boot(void)
{
    load(); /* the data folder may have been emptied (a fresh device) */
    if (s_fw.trial) {
        go_back("the new version was not kept");
    }
    unsigned build = 0;
    char version[48] = "";
    bool bought = false;
    if (!s_fw.pending && other_image(&build, version, &bought) && bought && build > s_fw.build) {
        LOG_W(TAG, "the other slot holds a higher version (%s): starting it", version);
        s_fw.build = build;
        snprintf(s_fw.version, sizeof(s_fw.version), "%s", version);
    }
    if (s_fw.pending) {
        s_fw.pending = false;
        if (other_image(&build, version, &bought)) {
            s_fw.old_build = s_fw.build;
            snprintf(s_fw.old_version, sizeof(s_fw.old_version), "%s", s_fw.version);
            s_fw.build = build;
            snprintf(s_fw.version, sizeof(s_fw.version), "%s", version);
            s_fw.trial = true;
            LOG_I(TAG, "starting %s (build %u) on trial", version, build);
            if (s_fw.fail) {
                s_fw.fail = false;
                go_back("the new version crashed");
            }
        } else {
            LOG_W(TAG, "the other slot holds no image that starts");
        }
    }
    save();
}

void hal_fw_id(hal_fw_id_t *id)
{
    id->version = st()->version;
    id->build = st()->build;
    id->device = "sim";
}

uint32_t hal_fw_slot(void)
{
    return SLOT_SIZE;
}

bool hal_fw_trial(void)
{
    return st()->trial;
}

static FILE *slot(const char *mode)
{
    char p[512];
    path(p, sizeof(p), "fwslot.bin");
    FILE *f = fopen(p, mode);
    if (!f && mode[0] == 'r' && mode[1] == '+') {
        f = fopen(p, "w+b");
    }
    return f;
}

bool hal_fw_erase(uint32_t off, uint32_t n)
{
    if (off % HAL_FW_SECTOR || n % HAL_FW_SECTOR || off > SLOT_SIZE || n > SLOT_SIZE - off) {
        return false;
    }
    FILE *f = slot("r+b");
    if (!f) {
        return false;
    }
    static uint8_t ff[HAL_FW_SECTOR];
    memset(ff, 0xFF, sizeof(ff));
    fseek(f, (long)off, SEEK_SET);
    bool ok = true;
    for (uint32_t i = 0; i < n && ok; i += HAL_FW_SECTOR) {
        ok = fwrite(ff, 1, sizeof(ff), f) == sizeof(ff);
    }
    return fclose(f) == 0 && ok;
}

bool hal_fw_write(uint32_t off, const void *buf, uint32_t n)
{
    if (off % HAL_FW_PAGE || n % HAL_FW_PAGE || off > SLOT_SIZE || n > SLOT_SIZE - off) {
        return false;
    }
    FILE *f = slot("r+b");
    if (!f) {
        return false;
    }
    /* Flash only clears bits: AND with what is there (erased: 0xFF) */
    uint8_t page[HAL_FW_PAGE];
    bool ok = true;
    for (uint32_t i = 0; i < n && ok; i += HAL_FW_PAGE) {
        memset(page, 0xFF, sizeof(page));
        fseek(f, (long)(off + i), SEEK_SET);
        size_t got = fread(page, 1, sizeof(page), f);
        (void)got;
        for (uint32_t k = 0; k < HAL_FW_PAGE; k++) {
            page[k] &= ((const uint8_t *)buf)[i + k];
        }
        fseek(f, (long)(off + i), SEEK_SET);
        ok = fwrite(page, 1, sizeof(page), f) == sizeof(page);
    }
    return fclose(f) == 0 && ok;
}

void hal_fw_read(uint32_t off, void *buf, uint32_t n)
{
    memset(buf, 0xFF, n);
    FILE *f = slot("rb");
    if (f) {
        fseek(f, (long)off, SEEK_SET);
        size_t got = fread(buf, 1, n, f);
        (void)got;
        fclose(f);
    }
}

bool hal_fw_start(void)
{
    st()->pending = true;
    save();
    hal_restart(); /* when the OS has stopped (sim/boot.c) */
    return true;
}

bool hal_fw_keep(void)
{
    if (st()->trial) {
        s_fw.trial = false;
        save();
        LOG_I(TAG, "keeping %s", s_fw.version);
        /* The slots swap roles: the other one now holds the old version, bought */
        char line[128];
        int n = snprintf(line, sizeof(line), "ALMANAC-SIM build=%u version=%s bought\n",
                         (unsigned)s_fw.old_build, s_fw.old_version);
        uint8_t page[HAL_FW_PAGE];
        memset(page, 0xFF, sizeof(page));
        memcpy(page, line, (size_t)n);
        hal_fw_erase(0, HAL_FW_SECTOR);
        hal_fw_write(0, page, sizeof(page));
    }
    return true;
}

/* Script `fw ...` (script.c) */
void sim_fw_set(uint32_t build, const char *version)
{
    st()->build = build;
    snprintf(s_fw.version, sizeof(s_fw.version), "%s", version);
    save();
}

void sim_fw_fail_next(void)
{
    st()->fail = true;
    save();
}
