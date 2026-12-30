#include "os/announce.h"
#include "os/alarm.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/alertsnd.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/tz.h"
#include "os/notify.h"
#include "os/exp.h"
#include "os/radio.h"
#include "os/sounds.h"
#include "os/volume.h"
#include "pda.h"
#include "os/tr.h"
#include "ui/form.h"

#define TAG "alarm"

typedef struct {
    int64_t when; /* -1 = disarmed */
    char label[ALARM_LABEL_MAX];
    char sound[ALERTSND_SPEC]; /* "" = the system's alarm sound */
    bool radio;                /* wakes to the radio (the Clock's alarm) */
    void (*fired)(void);
} alarm_t;

static alarm_t s_alarm[ALARM_SLOTS] = {
    [0 ... ALARM_SLOTS - 1] = {.when = -1},
};

static void (*s_rearm[ALARM_SLOTS])(void);

static const int16_t k_snooze[] = {1, 3, 5, 10, 15, 20, 30, 60, 120, 240, 1440};
#define SNOOZES ((int)(sizeof(k_snooze) / sizeof(k_snooze[0])))

int alarm_snooze_min(void)
{
    int m = (int)cfg_get_int("alarm.snooze", 5);
    return m < 1 || m > 1440 ? 5 : m;
}

void alarm_snooze_name(int min, char *out, int cap)
{
    if (min >= 1440) {
        snprintf(out, (size_t)cap, "%s", tr("1 day"));
    } else {
        int h = min >= 60, n = h ? min / 60 : min;
        snprintf(out, (size_t)cap, h ? (n == 1 ? tr("%d hour") : tr("%d hours")) : n == 1 ? tr("%d minute") : tr("%d minutes"), n);
    }
}

int alarm_choose_snooze(const char *title, int sel)
{
    char names[SNOOZES][24];
    const char *items[SNOOZES];
    int at = -1;
    for (int i = 0; i < SNOOZES; i++) {
        alarm_snooze_name(k_snooze[i], names[i], sizeof(names[i]));
        items[i] = names[i];
        at = k_snooze[i] == sel ? i : at;
    }
    int k = ui_choose(title, items, SNOOZES, at);
    return k < 0 ? 0 : k_snooze[k];
}

void alarm_set_rearm(alarm_slot_t slot, void (*rearm)(void))
{
    if ((unsigned)slot < ALARM_SLOTS) {
        s_rearm[slot] = rearm;
    }
}

void alarm_rearm_all(void)
{
    for (int i = 0; i < ALARM_SLOTS; i++) {
        if (s_rearm[i]) {
            s_rearm[i]();
        }
    }
}

static void program_rtc(void)
{
    hal_rtc_set_alarm(alarm_next());
}

void alarm_set(alarm_slot_t slot, int64_t when, const char *label, void (*fired)(void))
{
    if ((unsigned)slot >= ALARM_SLOTS) {
        return;
    }
    alarm_t *a = &s_alarm[slot];
    a->when = when < 0 ? -1 : when;
    a->fired = fired;
    snprintf(a->label, sizeof(a->label), "%s", label ? label : "Alarm");
    a->sound[0] = '\0'; /* the owner sets it after, if it has one */
    a->radio = false;
    if (when >= 0) {
        dt_t t;
        dt_from_secs(tz_local(when), &t);
        LOG_I(TAG, "slot %d armed for %04d-%02d-%02d %02d:%02d (%s)", slot, t.year, t.month,
              t.day, t.hour, t.min, a->label);
    }
    program_rtc();
}

/* What the record kept through turning off has no room for, kept in settings: each armed
 * slot's sound ("alarm.soundN") and whether it wakes to the radio ("alarm.radioN"). Written as
 * the device turns off, and only when they changed. Owners re-arm their slots at the start
 * with their next alarm, so the alarm that woke the device, or a snooze, rings with these. */
static void keep_key(int slot, const char *what, char *key, int cap)
{
    snprintf(key, (size_t)cap, "alarm.%s%d", what, slot);
}

void alarm_set_sound(alarm_slot_t slot, const char *spec)
{
    if ((unsigned)slot < ALARM_SLOTS) {
        snprintf(s_alarm[slot].sound, sizeof(s_alarm[slot].sound), "%s", spec ? spec : "");
    }
}

void alarm_set_radio(alarm_slot_t slot, bool radio)
{
    if ((unsigned)slot < ALARM_SLOTS) {
        s_alarm[slot].radio = radio;
    }
}

void alarm_keep(alarm_keep_t *out)
{
    for (int i = 0; i < ALARM_SLOTS; i++) {
        const alarm_t *a = &s_alarm[i];
        out->when[i] = a->when;
        memcpy(out->label[i], a->label, ALARM_LABEL_MAX);
        if (a->when < 0) {
            continue;
        }
        char key[24];
        keep_key(i, "sound", key, sizeof(key));
        if (strcmp(cfg_get_str(key, ""), a->sound)) {
            cfg_set_str(key, a->sound);
        }
        keep_key(i, "radio", key, sizeof(key));
        if (cfg_get_bool(key, false) != a->radio) {
            cfg_set_bool(key, a->radio);
        }
    }
}

void alarm_restore(const alarm_keep_t *k)
{
    for (int i = 0; i < ALARM_SLOTS; i++) {
        if (k->when[i] >= 0 && k->when[i] != s_alarm[i].when) {
            alarm_t *a = &s_alarm[i];
            a->when = k->when[i];
            memcpy(a->label, k->label[i], ALARM_LABEL_MAX);
            a->label[ALARM_LABEL_MAX - 1] = '\0';
            char key[24];
            keep_key(i, "sound", key, sizeof(key));
            snprintf(a->sound, sizeof(a->sound), "%s", cfg_get_str(key, ""));
            keep_key(i, "radio", key, sizeof(key));
            a->radio = cfg_get_bool(key, false);
            LOG_I(TAG, "slot %d kept through sleep (%s)", i, a->label);
        }
    }
    program_rtc();
}

int64_t alarm_get(alarm_slot_t slot)
{
    return (unsigned)slot < ALARM_SLOTS ? s_alarm[slot].when : -1;
}

int64_t alarm_next(void)
{
    int64_t next = -1;
    for (int i = 0; i < ALARM_SLOTS; i++) {
        if (s_alarm[i].when >= 0 && (next < 0 || s_alarm[i].when < next)) {
            next = s_alarm[i].when;
        }
    }
    return next;
}

int64_t alarm_next_daily(int64_t now, int minute)
{
    /* Local wall time, so the alarm stays at 7:00 across daylight-saving changes. */
    int32_t day = dt_day_of(tz_local(now));
    for (int i = 0; i < 3; i++) {
        int64_t t = tz_utc((int64_t)(day + i) * 86400 + (int64_t)minute * 60);
        if (t > now) {
            return t;
        }
    }
    return now + 86400;
}

static const char *(*s_namer[ALARM_SLOTS])(char *owner, int cap);

void alarm_set_namer(alarm_slot_t slot, const char *(*name)(char *owner, int cap))
{
    s_namer[slot] = name;
}

static void ring(alarm_slot_t slot)
{
    alarm_t *a = &s_alarm[slot];
    int64_t when = a->when;
    char label[ALARM_LABEL_MAX];
    snprintf(label, sizeof(label), "%s", a->label);
    char sound[ALERTSND_SPEC];
    snprintf(sound, sizeof(sound), "%s", a->sound);
    bool wake_radio = a->radio;
    void (*fired)(void) = a->fired;
    a->when = -1;
    program_rtc();

    dt_t t;
    dt_from_secs(tz_local(when), &t);
    char tm[16], msg[ALARM_LABEL_MAX + 24];
    dt_format_time(t.hour, t.min, tm, sizeof(tm));
    if (strchr(label, '\n')) {
        snprintf(msg, sizeof(msg), "%s", label); /* the owner wrote the whole text */
    } else {
        snprintf(msg, sizeof(msg), "%s\n%s", label, tm);
    }
    LOG_I(TAG, "ringing: %s at %s", label, tm);
    bool timer = slot == ALARM_TIMER; /* a timer has nothing to snooze */
    const char *title = timer ? "Timer" : "Alarm";
    char owner[32] = "";
    if (s_namer[slot]) { /* a card app's reminder: its name on top */
        title = s_namer[slot](owner, sizeof(owner));
    }
    /* Whose it is, for Do Not Disturb's choices (os/sounds.h). */
    const char *app = slot == ALARM_DATEBOOK ? "datebook" : slot == ALARM_APP ? owner : "clock";
    /* An alarm may wake to the radio (the Clock's "Wake to radio"); else its sound. Not
     * muted or kept quiet by Do Not Disturb: it vibrates then. */
    bool radio = false;
    if (wake_radio && snd_allowed(app, VOL_ALARM) == (SND_SOUND | SND_SHAKE)) {
        exp_settle(); /* woken from off: the Radio module is not found again yet */
        snd_alarm_hold(app, sound); /* the radio rings this if it can't start */
        radio = radio_wake();
    }
    if (announce_remind_on()) { /* Settings ▸ Speak Aloud: said before it rings */
        char said[ALARM_LABEL_MAX + 64];
        int n = snprintf(said, sizeof(said), "%s. ", tr(title));
        for (const char *c = msg; *c && n < (int)sizeof(said) - 3; c++) {
            if (*c == '\n') {
                said[n++] = ','; /* "Dentist, 10:00 AM" */
                said[n++] = ' ';
            } else {
                said[n++] = *c;
            }
        }
        said[n] = '\0';
        announce_remind(said);
    }
    if (!radio) {
        snd_alarm(app, sound); /* until a tap, or the alert closes */
    }
    int b = ui_alert(UI_ALERT_INFO, title, msg, timer ? "OK" : "OK|Snooze|Later...");
    snd_stop();
    if (radio) {
        radio_wake_end(b < 1); /* OK (or nobody there): it plays on, an hour at most */
    }
    int wait = alarm_snooze_min();
    if (b == 2) { /* how long, this once; Cancel, or nobody there: the usual time */
        int m = alarm_choose_snooze("Remind Again In", wait);
        wait = m ? m : wait;
    }
    if (b < 0) { /* nobody answered: it turned off, or another app took over */
        char text[ALARM_LABEL_MAX + 24], *nl;
        snprintf(text, sizeof(text), "%s at %s", label, tm);
        if ((nl = strchr(text, '\n')) != NULL) { /* "Tea is done\n3:00 timer": the first line */
            snprintf(nl, sizeof(text) - (size_t)(nl - text), " at %s", tm);
        }
        notify_post(app,
                    timer ? "Timer done" : slot == ALARM_APP ? "Reminder" : "Missed alarm", text);
    }
    if (b >= 1) {
        alarm_set(slot, hal_rtc_get() + wait * 60, label, fired);
        alarm_set_sound(slot, sound); /* the snooze rings as the alarm did */
        alarm_set_radio(slot, wake_radio);
        return;
    }
    if (fired) {
        fired();
    }
}

bool alarm_check(void)
{
    bool any = false;
    int64_t now = hal_rtc_get();
    for (int i = 0; i < ALARM_SLOTS; i++) {
        if (s_alarm[i].when >= 0 && s_alarm[i].when <= now) {
            ring((alarm_slot_t)i);
            any = true;
        }
    }
    return any;
}
