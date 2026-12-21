/*
 * battuse.c — what used the battery (battuse.h).
 */
#include "os/battuse.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/bt.h"
#include "os/call.h"
#include "os/cell.h"
#include "os/dt.h"
#include "os/exp.h"
#include "os/lid.h"
#include "os/light.h"
#include "os/media.h"
#include "os/torch.h"
#include "os/part.h"
#include "os/tz.h"

#define TAG      "battuse"
#define CLOCK_OK 1577836800 /* 2020: before that the clock isn't set */
#define TICK_MAX 120        /* seconds: a longer gap is a stall (the debugger, a held core) */

static battuse_day_t s_day;
static bool s_loaded;
static battuse_kind_t s_kind;
static char s_names[3][BATTUSE_NAME];
static int s_n;
static uint64_t s_last_ms, s_saved_ms;
static uint32_t s_left_ms; /* under a second not yet counted */

static int32_t today(void)
{
    int64_t now = hal_rtc_get();
    return now < CLOCK_OK ? -1 : dt_day_of(tz_local(now));
}

static bool write_block(const battuse_day_t *d)
{
    uint32_t at = (uint32_t)(((d->day % BATTUSE_DAYS) + BATTUSE_DAYS) % BATTUSE_DAYS) * sizeof(*d);
    int fd = hal_fs_open(BATTUSE_FILE, HAL_FS_WRITE | HAL_FS_UPDATE);
    if (fd < 0) { /* the first time: the whole file, empty blocks */
        fd = hal_fs_open(BATTUSE_FILE, HAL_FS_WRITE);
        if (fd < 0) {
            return false;
        }
        static const battuse_day_t empty;
        for (int i = 0; i < BATTUSE_DAYS; i++) {
            hal_fs_write(fd, &empty, sizeof(empty));
        }
    }
    bool ok = hal_fs_seek(fd, at) == (int32_t)at &&
              hal_fs_write(fd, d, sizeof(*d)) == (int)sizeof(*d);
    return hal_fs_close(fd) >= 0 && ok;
}

static bool read_block(int32_t day, battuse_day_t *out)
{
    uint32_t at = (uint32_t)(((day % BATTUSE_DAYS) + BATTUSE_DAYS) % BATTUSE_DAYS) * sizeof(*out);
    int fd = hal_fs_open(BATTUSE_FILE, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    bool ok = hal_fs_seek(fd, at) == (int32_t)at &&
              hal_fs_read(fd, out, sizeof(*out)) == (int)sizeof(*out);
    hal_fs_close(fd);
    return ok && out->magic == BATTUSE_MAGIC && out->day == day && out->n <= BATTUSE_ITEMS;
}

/* Today's block in s_day (a new day starts an empty one). */
static bool day_ready(void)
{
    int32_t d = today();
    if (d < 0) {
        return false;
    }
    if (s_loaded && s_day.day == d) {
        return true;
    }
    if (s_loaded) {
        write_block(&s_day); /* yesterday's, finished */
    }
    if (!read_block(d, &s_day)) {
        memset(&s_day, 0, sizeof(s_day));
        s_day.magic = BATTUSE_MAGIC;
        s_day.day = d;
    }
    s_loaded = true;
    return true;
}

static battuse_item_t *item(battuse_kind_t kind, const char *name)
{
    for (int i = 0; i < s_day.n; i++) {
        if (s_day.item[i].kind == kind && !strncmp(s_day.item[i].name, name, BATTUSE_NAME - 1)) {
            return &s_day.item[i];
        }
    }
    if (s_day.n < BATTUSE_ITEMS) {
        battuse_item_t *it = &s_day.item[s_day.n++];
        memset(it, 0, sizeof(*it));
        snprintf(it->name, sizeof(it->name), "%.*s", BATTUSE_NAME - 1, name); /* cut to fit */
        it->kind = (uint8_t)kind;
        return it;
    }
    return NULL;
}

/* name's item, or when the day's list is full the last one, which takes the rest. */
static battuse_item_t *slot(battuse_kind_t kind, const char *name)
{
    battuse_item_t *it = item(kind, name);
    return it ? it : &s_day.item[BATTUSE_ITEMS - 1];
}

void battuse_add(battuse_kind_t kind, const char *name, uint32_t secs, uint32_t tenth_ma, int times)
{
    if (!name || !name[0] || !day_ready()) {
        return;
    }
    battuse_item_t *it = slot(kind, name);
    it->secs += secs;
    it->charge += secs * tenth_ma;
    it->times = (uint16_t)(it->times + times > 0xFFFF ? 0xFFFF : it->times + times);
}

void battuse_init(void)
{
    s_loaded = false;
    s_last_ms = s_saved_ms = hal_time_ms();
    s_left_ms = 0;
    if (!day_ready()) {
        return;
    }
    /* The time off since the last turn-off is Standby, counted on the day it woke. */
    uint32_t off = s_day.off_at;
    if (!off) {
        battuse_day_t last;
        for (int back = 1; back < BATTUSE_DAYS && !off; back++) {
            if (read_block(s_day.day - back, &last) && last.off_at) {
                off = last.off_at;
                last.off_at = 0;
                write_block(&last);
            }
        }
    }
    s_day.off_at = 0;
    int64_t now = hal_rtc_get();
    if (off && now > (int64_t)off) {
        uint64_t secs = (uint64_t)(now - off);
        if (secs > (uint64_t)BATTUSE_DAYS * 86400) {
            secs = (uint64_t)BATTUSE_DAYS * 86400;
        }
        battuse_add(BU_STANDBY, "Standby", (uint32_t)secs, BATTUSE_MA_STANDBY, 0);
        if (cell_present() && cell_on()) { /* the modem stays on the network while off */
            battuse_add(BU_CELL, "Cellular", (uint32_t)secs, BATTUSE_MA_CELL, 0);
        }
    }
    write_block(&s_day);
}

void battuse_hold(battuse_kind_t kind, const char *const *names, int n)
{
    battuse_tick(); /* the time so far belongs to the one before */
    s_kind = kind;
    s_n = n < 0 ? 0 : n > 3 ? 3 : n;
    for (int i = 0; i < s_n; i++) {
        snprintf(s_names[i], sizeof(s_names[i]), "%s", names[i]);
        if (kind == BU_BG) {
            battuse_add(BU_BG, s_names[i], 0, 0, 1);
        }
    }
}

void battuse_hold_one(battuse_kind_t kind, const char *name)
{
    battuse_hold(kind, &name, name ? 1 : 0);
}

void battuse_tick(void)
{
    uint64_t now = hal_time_ms();
    uint64_t gone = now - s_last_ms + s_left_ms;
    if (gone < 1000) {
        return;
    }
    s_last_ms = now;
    uint32_t secs = (uint32_t)(gone / 1000);
    s_left_ms = (uint32_t)(gone % 1000);
    if (secs > TICK_MAX) {
        secs = TICK_MAX;
    }
    if (s_n && day_ready()) {
        uint32_t ma = s_kind == BU_APP ? BATTUSE_MA_AWAKE : s_kind == BU_STANDBY ? BATTUSE_MA_NAP : BATTUSE_MA_BG;
        for (int i = 0; i < s_n; i++) { /* shared: each gets its part of the charge */
            battuse_item_t *it = slot(s_kind, s_names[i]);
            it->secs += secs;
            it->charge += secs * ma / (uint32_t)s_n;
        }
    }
    int light = light_level();
    if (light > 0 && s_kind == BU_APP) {
        battuse_add(BU_LIGHT, "Front light", secs, (uint32_t)(BATTUSE_MA_LIGHT * light * light / 10000), 0);
    }
    if (hal_wifi_state() != HAL_WIFI_OFF) {
        battuse_add(BU_WIFI, "Wi-Fi", secs, BATTUSE_MA_WIFI, 0);
    }
    if (bt_enabled()) {
        battuse_add(BU_BT, "Bluetooth", secs, BATTUSE_MA_BT, 0);
    }
    if (media_playing()) {
        battuse_add(BU_MEDIA, "Music", secs, BATTUSE_MA_MEDIA, 0);
    }
    int lidlight = lid_light_pct();
    if (lidlight > 0) {
        battuse_add(BU_LIGHT, "Lid light", secs, (uint32_t)(BATTUSE_MA_LIDLIGHT * lidlight * lidlight / 10000), 0);
    }
    int torch = torch_pct();
    if (torch > 0) {
        battuse_add(BU_TORCH, "Flashlight", secs, (uint32_t)(BATTUSE_MA_TORCH * torch * torch / 10000), 0);
    }
    bool modem = cell_present() && cell_on();
    if (modem) {
        battuse_add(BU_CELL, "Cellular", secs, call_busy() ? BATTUSE_MA_CALL : BATTUSE_MA_CELL, 0);
    }
    const exp_module_t *m = exp_module();
    if (m && exp_powered() && !(modem && part_src(PDA_FEAT_CELLULAR) == PDA_HERE_MODULE)) {
        battuse_add(BU_MODULE, m->name[0] ? m->name : "Module", secs, BATTUSE_MA_MODULE, 0);
    }
    if (now - s_saved_ms >= (uint64_t)BATTUSE_SAVE_S * 1000u) {
        battuse_save(false);
    }
}

void battuse_save(bool off)
{
    battuse_tick();
    s_saved_ms = hal_time_ms();
    if (!day_ready()) {
        return;
    }
    int64_t now = hal_rtc_get();
    s_day.off_at = off && now > 0 && now < (int64_t)UINT32_MAX ? (uint32_t)now : 0;
    write_block(&s_day);
}

int battuse_read(battuse_day_t *out, int max)
{
    if (!day_ready()) {
        return 0;
    }
    int n = 0;
    for (int back = 0; back < max && back < BATTUSE_DAYS; back++) {
        if (back == 0) {
            out[n++] = s_day;
        } else if (read_block(s_day.day - back, &out[n])) {
            n++;
        }
    }
    return n;
}

int battuse_sum(const battuse_day_t *days, int ndays, battuse_sum_t *out, int max, uint64_t *total)
{
    int n = 0;
    *total = 0;
    for (int d = 0; d < ndays; d++) {
        for (int i = 0; i < days[d].n && i < BATTUSE_ITEMS; i++) {
            const battuse_item_t *it = &days[d].item[i];
            battuse_sum_t *s = NULL;
            for (int k = 0; k < n; k++) {
                if (!strncmp(out[k].name, it->name, BATTUSE_NAME - 1)) {
                    s = &out[k];
                    break;
                }
            }
            if (!s && n < max) {
                s = &out[n++];
                memset(s, 0, sizeof(*s));
                snprintf(s->name, sizeof(s->name), "%.*s", BATTUSE_NAME - 1, it->name);
            }
            *total += it->charge;
            if (!s) {
                continue;
            }
            s->charge += it->charge;
            if (it->kind < BU_KINDS) {
                s->secs[it->kind] += it->secs;
            }
            s->times += it->times;
        }
    }
    for (int i = 1; i < n; i++) { /* largest first (few rows: insertion sort) */
        battuse_sum_t t = out[i];
        int j = i - 1;
        while (j >= 0 && out[j].charge < t.charge) {
            out[j + 1] = out[j];
            j--;
        }
        out[j + 1] = t;
    }
    return n;
}
