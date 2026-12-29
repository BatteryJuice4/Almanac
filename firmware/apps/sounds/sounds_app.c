/*
 * sounds — Settings > Sounds: whether alarms and messages are heard, felt, both or
 * neither (only what this device has is offered), heard from the buzzer or the speaker on a
 * device with both (os/sounds.h "sound.out"), Do Not Disturb (also the launcher's bell) with
 * each app's choice in it (Apps...) and its schedule, and a tick for each tap (os/sounds.h). A choice is played at once, so the user knows what it is like.
 * With more than one sound output (os/aout.h), the speaker's volume line names the one in use
 * and a tap chooses another.
 */
#include "apps/sounds/sounds_app.h"

#include <stdio.h>
#include <string.h>

#include "apps/apps.h"
#include "apps/settings/settings.h"
#include "os/alertsnd.h"
#include "os/aout.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/part.h"
#include "os/pkg.h"
#include "os/sounds.h"
#include "os/tr.h"
#include "pda.h"
#include "ui/form.h"
#include "ui/pick.h"

enum {
    ID_FOR = 1,
    ID_OFF,
    ID_SHAKE,
    ID_SOUND,
    ID_BOTH,
    ID_NONE,
    ID_DND,
    ID_DND_APPS,
    ID_KEYS,
    ID_QUIET,
    ID_FROM_L,
    ID_FROM,
    ID_TO_L,
    ID_TO,
    ID_HINT,
    ID_VOL_L,
    ID_VOL,
    ID_MIC_L,
    ID_MIC,
    ID_TRY_A,
    ID_TRY_M,
    ID_OUT,
    ID_DONE
};

static char s_from[16], s_to[16];
static char s_out[HAL_BT_NAME_MAX + 4];
static ui_range_t s_vol = {70, 0, 100, 10};
static const char *const s_mic_items[] = {"Low", "Normal", "High"};
static const int k_gain[] = {25, 50, 80}; /* as Voice Memo's Recording Level */
static ui_list_t s_mic_list = {s_mic_items, 3, 1, 0, NULL};
static const char *const s_out_items[] = {"Buzzer", "Speaker"}; /* HAL_TONE_BUZZER, _SPEAKER */
static ui_list_t s_out_list = {s_out_items, 2, 0, 0, NULL};

static ui_widget_t s_w[] = {
    {ID_FOR, UI_LABEL, 0, {6, 22, 228, 14}, "Alarms and messages:", &ui_font_bold, 0, NULL},
    /* Only on a device with a buzzer and a speaker: which one is heard. */
    {ID_OUT, UI_POPUP, 0, {60, 21, 80, 15}, NULL, NULL, 0, &s_out_list},
    {ID_OFF, UI_PUSH, 0, {6, 40, 44, 18}, "Off", NULL, 1, NULL},
    {ID_SHAKE, UI_PUSH, 0, {49, 40, 64, 18}, "Vibrate", NULL, 1, NULL},
    {ID_SOUND, UI_PUSH, 0, {112, 40, 58, 18}, "Sound", NULL, 1, NULL},
    {ID_BOTH, UI_PUSH, 0, {169, 40, 50, 18}, "Both", NULL, 1, NULL},
    {ID_NONE, UI_LABEL, 0, {6, 40, 228, 36},
     "This device has no buzzer and no vibration motor.", NULL, 0, NULL, UI_A_WIDE,
     UI_S_LABEL_WRAP},
    {ID_DND, UI_CHECK, 0, {6, 68, 150, 15}, "Do Not Disturb", NULL, 0, NULL},
    /* What each app may do in it (os/alertsnd.h alertsnd_dnd). */
    {ID_DND_APPS, UI_BUTTON, 0, {160, 66, 64, 18}, "Apps...", NULL, 0, NULL},
    {ID_KEYS, UI_CHECK, 0, {6, 90, 220, 15}, "A tick for each tap", NULL, 0, NULL},
    {ID_QUIET, UI_CHECK, 0, {6, 112, 228, 15}, "Do Not Disturb on a schedule", NULL, 0, NULL},
    {ID_FROM_L, UI_LABEL, UI_F_RIGHT, {10, 132, 44, 16}, "From", NULL, 0, NULL},
    {ID_FROM, UI_SELECTOR, 0, {60, 132, 62, 16}, s_from, NULL, 0, NULL},
    {ID_TO_L, UI_LABEL, UI_F_RIGHT, {124, 132, 22, 16}, "to", NULL, 0, NULL},
    {ID_TO, UI_SELECTOR, 0, {152, 132, 62, 16}, s_to, NULL, 0, NULL},
    {ID_HINT, UI_LABEL, 0, {22, 152, 212, 24},
     "It turns itself on then. With the volume at 0, alerts only vibrate.", &ui_font_small, 0,
     NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    /* What Voice Memo and card apps play and record with, built in or a module's. */
    {ID_VOL_L, UI_LABEL, 0, {6, 178, 76, 14}, "Speaker", NULL, 0, NULL},
    {ID_VOL, UI_SLIDER, 0, {86, 179, 140, 12}, NULL, NULL, 0, &s_vol},
    {ID_MIC_L, UI_LABEL, 0, {6, 195, 76, 14}, "Microphone", NULL, 0, NULL},
    {ID_MIC, UI_POPUP, 0, {84, 195, 80, 15}, NULL, NULL, 0, &s_mic_list},
    {ID_TRY_A, UI_BUTTON, 0, {6, 188, 76, 18}, "Try Alarm", NULL, 0, NULL},
    /* The system's message sound and ringtone (os/alertsnd.h), each heard as it is marked. */
    {ID_TRY_M, UI_BUTTON, 0, {90, 188, 92, 18}, "Tones...", NULL, 0, NULL},
    {ID_DONE, UI_BUTTON, 0, {6, 216, 40, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
};

static ui_form_t s_form = {
    .title = "Sounds",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
};

static void set(int id, bool on, bool shown)
{
    ui_form_get(&s_form, (uint16_t)id)->flags =
        (uint8_t)((on ? UI_F_ON : 0) | (shown ? 0 : UI_F_HIDDEN));
}

static void sync(void)
{
    int have = snd_have(), mode = snd_mode() & have, from, to;
    bool quiet = snd_quiet(&from, &to);
    set(ID_OFF, mode == 0, have != 0);
    set(ID_SHAKE, mode == SND_SHAKE, have & SND_SHAKE);
    set(ID_SOUND, mode == SND_SOUND, have & SND_SOUND);
    set(ID_BOTH, mode == (SND_SOUND | SND_SHAKE), have == (SND_SOUND | SND_SHAKE));
    /* One of the two: the buttons stay side by side. */
    ui_form_get(&s_form, ID_SOUND)->r.x = have & SND_SHAKE ? 112 : 49;
    set(ID_NONE, false, have == 0);
    /* Two places the sound can come from: the choice, beside the line it is about. */
    bool two = (have & SND_SOUND) && snd_outs() == (HAL_TONE_BUZZER | HAL_TONE_SPEAKER);
    int out = snd_out() == HAL_TONE_SPEAKER ? 1 : 0;
    s_out_list.sel = (int16_t)out;
    ui_form_get(&s_form, ID_OUT)->text = s_out_items[out];
    set(ID_OUT, false, two);
    /* The line's long name and the choice do not fit side by side: "Alerts:" then. */
    ui_widget_t *lf = ui_form_get(&s_form, ID_FOR), *lo = ui_form_get(&s_form, ID_OUT);
    lf->text = two ? "Alerts:" : "Alarms and messages:";
    int lw = ui_text_width(&ui_font_bold, tr(lf->text));
    lf->r.w = (int16_t)(two ? lw + 2 : 228);
    lo->r.x = (int16_t)(lf->r.x + lw + 8);
    set(ID_DND, snd_dnd(), have != 0);
    set(ID_DND_APPS, false, have != 0);
    set(ID_KEYS, snd_keys(), have != 0);
    set(ID_QUIET, quiet, have != 0);
    bool hours = have && quiet;
    ui_form_get(&s_form, ID_FROM_L)->flags = (uint8_t)(UI_F_RIGHT | (hours ? 0 : UI_F_HIDDEN));
    ui_form_get(&s_form, ID_TO_L)->flags = (uint8_t)(UI_F_RIGHT | (hours ? 0 : UI_F_HIDDEN));
    set(ID_FROM, false, hours);
    set(ID_TO, false, hours);
    set(ID_HINT, false, hours);
    ui_form_get(&s_form, ID_HINT)->text =
        have & SND_SHAKE ? "It turns itself on then. With the volume at 0, alerts only vibrate."
                         : "It turns itself on then.";
    set(ID_TRY_A, false, mode != 0 && !snd_dnd());
    set(ID_TRY_M, false, mode != 0 && !snd_dnd());
    bool spk = aout_src() != 0, mic = part_src(PDA_FEAT_MICROPHONE) != 0;
    int gain = (int)cfg_get_int("voice.gain", 50), k = gain < 38 ? 0 : gain < 65 ? 1 : 2;
    s_vol.value = (int16_t)cfg_get_int("voice.volume", 70);
    s_mic_list.sel = (int16_t)k;
    ui_form_get(&s_form, ID_MIC)->text = s_mic_items[k];
    set(ID_VOL_L, false, spk);
    set(ID_VOL, false, spk);
    /* Several outputs: the line names the one in use, and a tap chooses. */
    int outs[AOUT_KINDS];
    ui_widget_t *vl = ui_form_get(&s_form, ID_VOL_L), *vs = ui_form_get(&s_form, ID_VOL);
    bool choose = aout_list(outs, AOUT_KINDS) > 1;
    vl->kind = choose ? UI_SELECTOR : UI_LABEL;
    vl->r.w = choose ? 100 : 76;
    vl->r.y = choose ? 177 : 178;
    vl->r.h = choose ? 16 : 14;
    vs->r.x = choose ? 112 : 86;
    vs->r.w = choose ? 114 : 140;
    snprintf(s_out, sizeof(s_out), "%s", aout_name(aout_current()));
    vl->text = choose ? s_out : tr("Speaker");
    set(ID_MIC_L, false, mic);
    set(ID_MIC, false, mic);
    /* With those two lines the Try buttons go beside Done. */
    ui_widget_t *ta = ui_form_get(&s_form, ID_TRY_A), *tm = ui_form_get(&s_form, ID_TRY_M);
    bool low = spk || mic;
    ta->r.x = low ? 52 : 6;
    tm->r.x = low ? 134 : 90;
    ta->r.y = tm->r.y = low ? ui_form_get(&s_form, ID_DONE)->r.y - 1 : 188;
    dt_format_time(from / 60, from % 60, s_from, sizeof(s_from));
    dt_format_time(to / 60, to % 60, s_to, sizeof(s_to));
}

/* Do Not Disturb's choice for each app: a list of the launcher's apps by name with the choice
 * of each; choosing one asks Silent, Vibrate only (with a motor) or Sound. Until Cancel. */
static void dnd_apps(void)
{
    static const char *const k_choice[] = {"Silent", "Vibrate only", "Sound"}; /* ALERTSND_DND_* */
    bool motor = (snd_have() & SND_SHAKE) != 0;
    int cap = apps_builtin_count + pkg_count(), n = 0, sel = -1;
    size_t mark = os_app_heap_mark();
    const os_app_t **apps = os_app_alloc(sizeof(*apps) * (size_t)(cap > 0 ? cap : 1));
    char *lines = os_app_alloc((size_t)(cap > 0 ? cap : 1) * 64);
    const char **items = os_app_alloc(sizeof(char *) * (size_t)(cap > 0 ? cap : 1));
    if (!apps || !lines || !items) {
        os_app_heap_release(mark);
        return;
    }
    for (int i = 0; i < cap; i++) { /* by the name shown */
        const os_app_t *a =
            i < apps_builtin_count ? apps_builtin[i] : &pkg_get(i - apps_builtin_count)->app;
        if (a->flags & OS_APP_HIDDEN) {
            continue;
        }
        int at = n++;
        while (at > 0 && strcmp(tr(apps[at - 1]->title), tr(a->title)) > 0) {
            apps[at] = apps[at - 1];
            at--;
        }
        apps[at] = a;
    }
    for (;;) {
        for (int k = 0; k < n; k++) {
            int c = alertsnd_dnd(apps[k]->name);
            snprintf(lines + k * 64, 64, "%s: %s", tr(apps[k]->title),
                     tr(k_choice[c == ALERTSND_DND_VIBRATE && !motor ? 0 : c]));
            items[k] = lines + k * 64;
        }
        sel = ui_choose(tr("In Do Not Disturb"), items, n, sel);
        if (sel < 0) {
            break;
        }
        const char *opts[3];
        int map[3], m = 0, now = alertsnd_dnd(apps[sel]->name), at = 0;
        for (int c = 0; c < 3; c++) {
            if (c == ALERTSND_DND_VIBRATE && !motor) {
                continue;
            }
            at = c == now ? m : at;
            map[m] = c;
            opts[m++] = tr(k_choice[c]);
        }
        int k = ui_choose(tr(apps[sel]->title), opts, m, at);
        if (k >= 0) {
            alertsnd_set_dnd(apps[sel]->name, map[k]);
        }
    }
    os_app_heap_release(mark);
}

/* The system's sounds: the message sound, and the ringtone where calls can come (a cellular
 * part). Choosing one opens the sounds; until Cancel. */
static void choose_tones(void)
{
    /* Messages and alarms; the ringtone where calls can come. */
    static const struct {
        const char *what, *title;
        int kind;
    } k_tones[] = {{"Messages", "Message Sound", ALERTSND_MESSAGE},
                   {"Alarms", "Alarm Sound", ALERTSND_ALARM},
                   {"Ringtone", "Ringtone", ALERTSND_RING}};
    int count = part_src(PDA_FEAT_CELLULAR) ? 3 : 2;
    int sel = 0;
    for (;;) {
        char lines[3][64];
        const char *items[3];
        for (int i = 0; i < count; i++) {
            char spec[ALERTSND_SPEC], t[ALERTSND_TITLE];
            alertsnd_system(k_tones[i].kind, spec, sizeof(spec));
            alertsnd_title("", spec, k_tones[i].kind, t, sizeof(t));
            snprintf(lines[i], sizeof(lines[i]), "%s: %s", tr(k_tones[i].what), t);
            items[i] = lines[i];
        }
        int i = ui_choose(tr("Tones"), items, count, sel);
        if (i < 0) {
            return;
        }
        sel = i;
        int kind = k_tones[i].kind;
        char spec[ALERTSND_SPEC];
        alertsnd_system(kind, spec, sizeof(spec));
        if (alertsnd_pick(k_tones[i].title, "", kind, 0, spec, sizeof(spec))) {
            alertsnd_set_system(kind, spec); /* alarms with no sound of their own read it */
        }
    }
}

static void redraw(void)
{
    sync();
    ui_form_draw(&s_form);
}

static void sounds_start(void)
{
    s_form.track = -1;
    redraw();
}

bool sounds_choose_output(void)
{
    int outs[AOUT_KINDS], n = aout_list(outs, AOUT_KINDS), sel = 0;
    const char *items[AOUT_KINDS];
    for (int i = 0; i < n; i++) {
        items[i] = aout_name(outs[i]);
        sel = outs[i] == aout_current() ? i : sel;
    }
    if (n == 0) {
        ui_alert(UI_ALERT_INFO, tr("Sound Output"), tr("Nothing to play sound on."), tr("OK"));
        return false;
    }
    int k = ui_choose(tr("Sound Output"), items, n, sel);
    if (k < 0) {
        return false;
    }
    aout_pick(k == 0 ? AOUT_NONE : outs[k]); /* the newest: as if nothing was picked */
    return true;
}

static void choose_mode(int mode)
{
    snd_set_mode(mode); /* saved when the app stops */
    redraw();
    snd_try(PDA_SOUND_MESSAGE);
}

static void sounds_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW || e->type == EVT_FEATURE || e->type == EVT_NOTIFY ||
        (e->type == EVT_AOUT && e->ctl.id == AOUT_EV_CHANGED)) {
        redraw();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_SCL_CHANGED && e->ctl.id == ID_VOL) {
        cfg_set_int("voice.volume", s_vol.value); /* saved when the app stops */
        return;
    }
    if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_OUT) {
        /* saved when the app stops */
        snd_set_out(e->ctl.value == 1 ? HAL_TONE_SPEAKER : HAL_TONE_BUZZER);
        redraw();
        snd_try(PDA_SOUND_MESSAGE); /* heard where it now comes from */
        return;
    }
    if (e->type == EVT_POPUP_SELECT && e->ctl.id == ID_MIC) {
        cfg_set_int("voice.gain", k_gain[e->ctl.value < 0 || e->ctl.value > 2 ? 1 : e->ctl.value]);
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    int from, to;
    bool quiet = snd_quiet(&from, &to);
    switch (e->ctl.id) {
    case ID_OFF:
        choose_mode(0);
        break;
    case ID_SHAKE:
        choose_mode(SND_SHAKE);
        break;
    case ID_SOUND:
        choose_mode(SND_SOUND);
        break;
    case ID_BOTH:
        choose_mode(SND_SOUND | SND_SHAKE);
        break;
    case ID_DND:
        snd_set_dnd(e->ctl.value != 0); /* EVT_NOTIFY draws the page again */
        break;
    case ID_DND_APPS:
        dnd_apps();
        redraw();
        break;
    case ID_KEYS:
        snd_set_keys(e->ctl.value != 0);
        break;
    case ID_QUIET:
        snd_set_quiet(e->ctl.value != 0, from, to);
        redraw();
        break;
    case ID_FROM:
    case ID_TO: {
        int *t = e->ctl.id == ID_FROM ? &from : &to;
        if (ui_pick_time_one(e->ctl.id == ID_FROM ? "Do Not Disturb From" : "Do Not Disturb Until", t,
                             false)) {
            snd_set_quiet(quiet, from, to);
        }
        redraw();
        break;
    }
    case ID_TRY_A:
        snd_try(PDA_SOUND_ALARM); /* until the next tap */
        break;
    case ID_TRY_M:
        choose_tones();
        redraw();
        break;
    case ID_VOL_L:
        sounds_choose_output();
        redraw();
        break;
    case ID_DONE:
        settings_page_done();
        break;
    default:
        break;
    }
}

static void sounds_stop(void)
{
    snd_stop();
}

const os_app_t sounds_app = {
    .name = "sounds",
    .title = "Sounds",
    .start = sounds_start,
    .handle = sounds_handle,
    .stop = sounds_stop,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
