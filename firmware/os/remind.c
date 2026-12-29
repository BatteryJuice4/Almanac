/*
 * remind.c — card apps' reminders and background runs (remind.h).
 */
#include "os/remind.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/alarm.h"
#include "os/app_perm.h"
#include "os/evt.h"
#include "os/fs.h"
#include "os/net.h"
#include "os/notify.h"
#include "os/open.h"
#include "os/os.h"
#include "os/pda_rt.h"
#include "os/pkg.h"
#include "os/tz.h"

#define TAG "remind"

typedef struct {
    char id[PKG_ID_MAX + 1];
    uint8_t slot;
    bool pending;  /* it rang while the app was closed: PDA_EVT_REMINDER at its start */
    int64_t when;  /* RTC seconds; 0 once it rang */
    char text[PDA_REMINDER_TEXT_MAX];
} rem_t;

typedef struct {
    char id[PKG_ID_MAX + 1];
    int32_t minutes;
    int64_t last; /* RTC seconds of the last run, 0 = never */
} bg_t;

/* In hal_sched_area() from HAL_SCHED_REMIND_AT: room for s_remcap (REMIND_MAX, or 0 without
 * PSRAM). */
static rem_t *s_rem;
static int s_nrem, s_remcap;

_Static_assert(HAL_SCHED_REMIND_AT + REMIND_MAX * sizeof(rem_t) <= HAL_SCHED_AREA_BYTES,
               "reminders fit hal_sched_area()");
static bg_t s_bg[BGAPP_MAX];
static int s_nbg;
static int s_ringing = -1; /* the reminder armed in ALARM_APP */
static char s_ringing_id[PKG_ID_MAX + 1];

static bool asks(const pkg_info_t *info)
{
    return info->background;
}

static const app_perm_t s_perm = {
    "background", REMIND_PERM_FILE, "Background",
    "Let %s run for a few seconds now and then while the Almanac is off? It uses a little "
    "of the battery. You can change this in the app's Info.",
    asks};

int remind_perm(const char *id)
{
    return app_perm_get(&s_perm, id);
}

void remind_set_perm(const char *id, int allowed)
{
    app_perm_set(&s_perm, id, allowed);
    if (allowed == 0) { /* refused: no more runs */
        for (int i = 0; i < s_nbg; i++) {
            if (!strcmp(s_bg[i].id, id)) {
                s_bg[i] = s_bg[--s_nbg];
                break;
            }
        }
    }
}

static void save(void)
{
    fs_writer_t w;
    if (fs_writer_open(&w, REMIND_FILE) < 0) {
        LOG_W(TAG, "can't write %s", REMIND_FILE);
        return;
    }
    for (int i = 0; i < s_nrem; i++) {
        const rem_t *r = &s_rem[i];
        fs_writer_printf(&w, "r %s %u %lld %d %s\n", r->id, r->slot, (long long)r->when, r->pending,
                         r->text);
    }
    for (int i = 0; i < s_nbg; i++) {
        fs_writer_printf(&w, "b %s %ld %lld\n", s_bg[i].id, (long)s_bg[i].minutes, (long long)s_bg[i].last);
    }
    fs_writer_commit(&w);
}

static void fired(void);

/* Arms ALARM_APP with the earliest reminder to come (none: disarms it). */
static void arm(void)
{
    int best = -1;
    for (int i = 0; i < s_nrem; i++) {
        if (s_rem[i].when > 0 && (best < 0 || s_rem[i].when < s_rem[best].when)) {
            best = i;
        }
    }
    s_ringing = best;
    if (best < 0) {
        s_ringing_id[0] = '\0';
        alarm_set(ALARM_APP, -1, "", NULL);
        return;
    }
    snprintf(s_ringing_id, sizeof(s_ringing_id), "%s", s_rem[best].id);
    alarm_set(ALARM_APP, s_rem[best].when, s_rem[best].text, fired);
}

/* After the alert: the app hears of it now, or at its next start. */
static void fired(void)
{
    if (s_ringing >= 0 && s_ringing < s_nrem) {
        rem_t *r = &s_rem[s_ringing];
        r->when = 0;
        const pkg_t *open = pkg_of(os_current_app()); /* (pda_rt_id() outlives its app) */
        if (open && !strcmp(open->info.id, r->id) && !os_background()) {
            evt_post_ctl(EVT_REMINDER, r->slot, 0);
            *r = s_rem[--s_nrem]; /* told: gone */
        } else {
            r->pending = true;
        }
        save();
    }
    arm();
}

static const char *namer(char *owner, int cap)
{
    snprintf(owner, (size_t)cap, "%s", s_ringing_id);
    const pkg_t *p = pkg_find(s_ringing_id);
    return p && p->info.name[0] ? p->info.name : "Reminder";
}

static void rearm_hook(void)
{
    arm(); /* the clock moved */
}

void remind_init(void)
{
    s_nrem = s_nbg = 0;
    size_t size = 0;
    char *area = hal_sched_area(&size);
    s_rem = (rem_t *)(area + HAL_SCHED_REMIND_AT);
    s_remcap = size >= HAL_SCHED_REMIND_AT + REMIND_MAX * sizeof(rem_t) ? REMIND_MAX : 0;
    fs_reader_t rd;
    if (fs_reader_open(&rd, REMIND_FILE) >= 0) {
        char line[PKG_ID_MAX + PDA_REMINDER_TEXT_MAX + 64];
        while (fs_reader_line(&rd, line, sizeof(line)) >= 0) {
            char id[PKG_ID_MAX + 1];
            int n = 0;
            if (line[0] == 'r' && s_nrem < s_remcap) {
                rem_t *r = &s_rem[s_nrem];
                unsigned slot;
                long long when;
                int pend;
                if (sscanf(line, "r %24s %u %lld %d %n", id, &slot, &when, &pend, &n) == 4 && n &&
                    slot < PDA_REMINDERS_MAX && pkg_valid_id(id)) {
                    memset(r, 0, sizeof(*r));
                    snprintf(r->id, sizeof(r->id), "%s", id);
                    r->slot = (uint8_t)slot;
                    r->when = when;
                    r->pending = pend != 0;
                    snprintf(r->text, sizeof(r->text), "%s", line + n);
                    s_nrem++;
                }
            } else if (line[0] == 'b' && s_nbg < BGAPP_MAX) {
                long mins;
                long long last;
                if (sscanf(line, "b %24s %ld %lld", id, &mins, &last) == 3 && pkg_valid_id(id) &&
                    mins >= PDA_BACKGROUND_MIN) {
                    bg_t *b = &s_bg[s_nbg++];
                    snprintf(b->id, sizeof(b->id), "%s", id);
                    b->minutes = (int32_t)mins;
                    b->last = last;
                }
            }
        }
        fs_reader_close(&rd);
    }
    alarm_set_rearm(ALARM_APP, rearm_hook);
    alarm_set_namer(ALARM_APP, namer);
    arm();
}

static int find(const char *id, int slot)
{
    for (int i = 0; i < s_nrem; i++) {
        if (s_rem[i].slot == slot && !strcmp(s_rem[i].id, id)) {
            return i;
        }
    }
    return -1;
}

int remind_set(int slot, int64_t when, const char *text)
{
    const char *id = pda_rt_id();
    if (!id[0]) {
        return PDA_E_DENIED;
    }
    if (slot < 0 || slot >= PDA_REMINDERS_MAX) {
        return PDA_E_INVAL;
    }
    int i = find(id, slot);
    if (when <= 0) {
        if (i >= 0) {
            s_rem[i] = s_rem[--s_nrem];
            save();
            arm();
        }
        return PDA_OK;
    }
    int64_t at = tz_utc(when); /* the app speaks local time, as pda_time() */
    if (at <= hal_rtc_get()) {
        return PDA_E_INVAL;
    }
    if (i < 0) {
        if (s_nrem >= s_remcap) {
            return PDA_E_LIMIT;
        }
        i = s_nrem++;
    }
    rem_t *r = &s_rem[i];
    memset(r, 0, sizeof(*r));
    snprintf(r->id, sizeof(r->id), "%s", id);
    r->slot = (uint8_t)slot;
    r->when = at;
    /* one line: the file keeps a reminder a line */
    snprintf(r->text, sizeof(r->text), "%s", text && text[0] ? text : "Reminder");
    for (char *c = r->text; *c; c++) {
        *c = *c == '\n' || *c == '\r' ? ' ' : *c;
    }
    save();
    arm();
    return PDA_OK;
}

int64_t remind_get(int slot)
{
    int i = find(pda_rt_id(), slot);
    return i < 0 || s_rem[i].when <= 0 ? -1 : tz_local(s_rem[i].when);
}

int remind_background(int32_t minutes)
{
    const char *id = pda_rt_id();
    if (!id[0]) {
        return PDA_E_DENIED;
    }
    int i = 0;
    while (i < s_nbg && strcmp(s_bg[i].id, id)) {
        i++;
    }
    if (minutes <= 0) {
        if (i < s_nbg) {
            s_bg[i] = s_bg[--s_nbg];
            save();
        }
        return PDA_OK;
    }
    if (!app_perm_allowed(&s_perm)) {
        return PDA_E_DENIED;
    }
    minutes = minutes < PDA_BACKGROUND_MIN ? PDA_BACKGROUND_MIN : minutes;
    if (i == s_nbg) {
        if (s_nbg >= BGAPP_MAX) {
            return PDA_E_LIMIT;
        }
        memset(&s_bg[s_nbg++], 0, sizeof(s_bg[0]));
        snprintf(s_bg[i].id, sizeof(s_bg[i].id), "%s", id);
        s_bg[i].last = hal_rtc_get(); /* the first run one interval from now */
    } else if (s_bg[i].minutes == minutes) {
        return PDA_OK;
    }
    s_bg[i].minutes = minutes;
    save();
    LOG_I(TAG, "%s: in the background every %ld min", id, (long)minutes);
    return PDA_OK;
}

void remind_app_started(const char *id)
{
    bool changed = false;
    for (int i = s_nrem - 1; i >= 0; i--) {
        if (s_rem[i].pending && !strcmp(s_rem[i].id, id)) {
            if (!os_background()) {
                evt_post_ctl(EVT_REMINDER, s_rem[i].slot, 0);
                s_rem[i] = s_rem[--s_nrem];
                changed = true;
            }
        }
    }
    if (changed) {
        save();
        arm();
    }
}

void remind_forget_app(const char *id)
{
    bool changed = false;
    for (int i = s_nrem - 1; i >= 0; i--) {
        if (!strcmp(s_rem[i].id, id)) {
            s_rem[i] = s_rem[--s_nrem];
            changed = true;
        }
    }
    for (int i = s_nbg - 1; i >= 0; i--) {
        if (!strcmp(s_bg[i].id, id)) {
            s_bg[i] = s_bg[--s_nbg];
            changed = true;
        }
    }
    if (changed) {
        save();
        arm();
    }
}

const char *remind_ringing_app(void)
{
    return s_ringing_id;
}

/* May app `i` run now: still installed, still allowed. */
static bool can_run(int i)
{
    return pkg_find(s_bg[i].id) && remind_perm(s_bg[i].id) == 1;
}

static int64_t due(int i)
{
    return s_bg[i].last + (int64_t)s_bg[i].minutes * 60;
}

int64_t remind_bg_next(void)
{
    int64_t best = -1;
    for (int i = 0; i < s_nbg; i++) {
        if (can_run(i) && (best < 0 || due(i) < best)) {
            best = due(i);
        }
    }
    return best;
}

bool remind_bg_net_due(void)
{
    int64_t soon = hal_rtc_get() + 10 * 60;
    for (int i = 0; i < s_nbg && net_enabled(); i++) {
        const pkg_t *p = pkg_find(s_bg[i].id);
        if (p && p->info.net && can_run(i) && due(i) <= soon) {
            return true;
        }
    }
    return false;
}

const char *remind_bg_take(int64_t by)
{
    static char id[PKG_ID_MAX + 1];
    for (int i = 0; i < s_nbg; i++) {
        if (can_run(i) && due(i) <= by) {
            s_bg[i].last = hal_rtc_get();
            snprintf(id, sizeof(id), "%s", s_bg[i].id);
            save();
            return id;
        }
    }
    return NULL;
}

/* ---- pda.h revision 44 ---- */

int pda_reminder_set(int slot, int64_t when, const char *text)
{
    return remind_set(slot, when, text);
}

int64_t pda_reminder_get(int slot)
{
    return remind_get(slot);
}

int pda_background_every(int32_t minutes)
{
    return remind_background(minutes);
}

int pda_launch_reason(void)
{
    if (os_background()) {
        return PDA_LAUNCH_BACKGROUND;
    }
    int k = open_launch_kind(); /* revision 45: opened with a link, a file or text */
    return k >= 0 ? k : PDA_LAUNCH_NORMAL;
}
