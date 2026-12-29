/* native_rt.c — see native_rt.h. */
#include "os/native_rt.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/applog.h"
#include "os/native_bin.h"
#include "os/os.h"
#include "os/pda_rt.h"
#include "os/pkg.h"
#include "pda_table.h"
#include "ui/form.h"

#define TAG "native"

extern const pda_api_table_t pda_api_table; /* os/pda_table.c (generated) */

static const pda_app_t *s_app;
static char s_title[32];

static void fail(const char *why)
{
    LOG_E(TAG, "%s: %s", s_title, why);
    applog_crash(why);
    char body[200];
    snprintf(body, sizeof(body), "%s can't start:\n\n%s", s_title, why);
    ui_alert(UI_ALERT_ERROR, "App Error", body, "OK");
    os_switch_app(os_home());
}

static void deliver(const pda_event_t *e)
{
    if (s_app && s_app->event) {
        pda_rt_clip_begin();
        s_app->event(e);
        pda_rt_clip_end();
    }
}

static void redraw(void)
{
    pda_event_t e = {.type = PDA_EVT_REDRAW, .time_ms = pda_millis()};
    pda_rt_clip_begin();
    pda_form_draw();
    pda_rt_clip_end();
    deliver(&e);
}

static void native_start(void)
{
    const pkg_t *p = pkg_of(os_current_app());
    if (!p) {
        os_switch_app(os_home());
        return;
    }
    s_app = NULL; /* never the last app's (a power cut skips native_stop; its code is gone) */
    snprintf(s_title, sizeof(s_title), "%s", p->info.name);
    pda_rt_begin(p->info.id, p->info.any_screen);
    char dir[HAL_FS_PATH_MAX], err[120] = "";
    pkg_dir(p->info.id, dir, sizeof(dir));
    pda_rt_set_package_dir(dir);
    LOG_I(TAG, "starting %s (%s)", p->info.id, p->info.native);
    const pda_app_t *app = hal_native_open(dir, p->info.native, &pda_api_table, err, sizeof(err));
    if (!app) {
        fail(err[0] ? err : "it could not be loaded");
        return;
    }
    if (app->api_version != PDA_API_VERSION) {
        hal_native_close();
        fail("it was built for another version of the system");
        return;
    }
    s_app = app;
    if (s_app->start) {
        pda_rt_clip_begin();
        s_app->start();
        pda_rt_clip_end();
    }
    if (s_app) { /* start() may have called pda_exit() */
        redraw();
    }
}

static void native_handle(const evt_t *e)
{
    if (!s_app) {
        return;
    }
    pda_event_t pe;
    if (!pda_rt_translate(e, &pe)) {
        return;
    }
    if (pe.type == PDA_EVT_REDRAW) {
        redraw();
    } else {
        deliver(&pe);
    }
}

static void native_stop(void)
{
    if (s_app) {
        if (s_app->stop) {
            s_app->stop();
        }
        s_app = NULL;
        hal_native_close();
    }
    pda_rt_end();
}

void native_rt_init(void)
{
    pkg_set_native_runtime(native_start, native_handle, native_stop);
}

uintptr_t native_rt_load_bin(const char *dir, const char *native, char *err, int cap)
{
    char path[HAL_FS_PATH_MAX], file[32];
    int machine = native_bin_machine();
    if (machine < 0) {
        snprintf(err, (size_t)cap, "This device can't run this kind of app");
        return 0;
    }
    if (!native_bin_file(native, machine, file, sizeof(file)) ||
        snprintf(path, sizeof(path), "%s/%s", dir, file) >= (int)sizeof(path)) {
        snprintf(err, (size_t)cap, "path too long");
        return 0;
    }
    hal_fs_entry_t st;
    if (hal_fs_stat(path, &st) < 0) {
        snprintf(err, (size_t)cap,
                 "This app wasn't built for this device's processor (%s). It doesn't include %s.",
                 native_bin_machine_name(machine), file);
        return 0;
    }
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        snprintf(err, (size_t)cap, "can't open %s", file);
        return 0;
    }
    pda_bin_header_t h;
    uintptr_t entry = 0;
    if (hal_fs_read(fd, &h, sizeof(h)) != (int)sizeof(h)) {
        snprintf(err, (size_t)cap, "%s is too short", file);
    } else if (!native_bin_check(&h, (uint32_t)st.size, err, cap)) {
        /* err says why */
    } else if ((int)h.machine != machine) {
        snprintf(err, (size_t)cap, "%s holds code for %s, not %s", file,
                 native_bin_machine_name((int)h.machine), native_bin_machine_name(machine));
    } else if (hal_fs_seek(fd, h.header_size) >= 0) {
        uint32_t want = native_bin_mem_size(&h), align = native_bin_align(&h);
        uint8_t *mem = os_app_alloc(want + align - 1u);
        if (mem) {
            mem = (uint8_t *)(((uintptr_t)mem + align - 1u) & ~(uintptr_t)(align - 1u));
        }
        int body = (int)(h.image_size + 4u * h.reloc_count);
        if (!mem) {
            snprintf(err, (size_t)cap, "not enough memory (%u KB)", (unsigned)(want / 1024));
        } else if (hal_fs_read(fd, mem, body) != body) {
            snprintf(err, (size_t)cap, "can't read %s", file);
        } else if (native_bin_place(&h, mem, (uint32_t)(uintptr_t)mem, err, cap)) {
            entry = (uintptr_t)mem + h.entry; /* Thumb bit included */
        }
    }
    hal_fs_close(fd);
    return entry;
}
