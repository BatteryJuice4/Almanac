/*
 * alertsnd.c — alert sounds by name (alertsnd.h). The built-in sounds are our own short
 * tunes, written for a piezo's loudest range (about 1-4 kHz, octaves 6 and 7). Files are
 * read into the scratch part of hal_alert_area(), never the app heap (Address Book and Date
 * Book fill that with records).
 */
#include "os/alertsnd.h"

#include <stdio.h>
#include <string.h>

#include "os/alertwav.h"
#include "os/cfg.h"
#include "os/json.h"
#include "os/pkg.h"
#include "os/tr.h"
#include "os/tune.h"
#include "pda.h"

#define TAG "alertsnd"

#define N(a)          ((int)(sizeof(a) / sizeof((a)[0])))
#define RING_MS       100000           /* a ring lasts longer than any network rings */
#define RING_GAP_MS   800              /* added after a ringtone that ends on a note */
#define ALARM_MS      85000            /* an alarm's length: SND_ALARM_MS (os/sounds.h) */
#define APP_NAME_MAX  32               /* "app:NAME": a manifest's key */
#define APP_KEY       (PKG_ID_MAX + 8) /* an app's name as a key in the overrides file */
#define SCRATCH_BYTES (HAL_ALERT_PICK_AT - HAL_ALERT_SCRATCH_AT)

/* "standard": the sounds alerts had before names (os/sounds.c, 2026-12-12). */
static const hal_tone_t k_message[] = {{2400, 90, true}, {0, 60, true}, {3200, 130, true}};
static const hal_tone_t k_call[] = {{2600, 70, true},  {3100, 70, true}, {2600, 70, true},
                                    {3100, 70, true},  {0, 120, false},  {3100, 140, true},
                                    {2600, 140, true}, {0, 1800, false}};
static const hal_tone_t k_alarm[] = {{3000, 120, true}, {0, 80, true},     {3000, 120, true},
                                     {0, 80, true},     {3000, 120, true}, {0, 900, false}};

typedef struct {
    const char *spec, *title, *tune; /* tune NULL: "standard" */
    bool ring;
} builtin_t;

static const builtin_t k_builtin[] = {
    {"standard", "Standard", NULL, false},
    {"chime", "Chime", "T150 O7 G8 E8 C4", false},
    {"ping", "Ping", "T240 O7 E16 B8", false},
    {"chirp", "Chirp", "T255 O7 L32 CDEG R16 CDEG", false},
    {"drop", "Drop", "T200 O7 G16 E16 C16 <G8", false},
    {"knock", "Knock", "T200 O6 G16 R16 G16 R8 G16 R16 G16", false},
    {"trill", "Trill", "T255 O7 L32 CECECECE", false},
    {"marimba", "Marimba", "T180 O6 C8 E8 G8 >C8 <G8 E8 C4 R2", true},
    {"oldbell", "Old Bell", "T255 O7 L32 CDCDCDCDCDCDCDCDCDCD R4 CDCDCDCDCDCDCDCDCDCD R1", true},
    {"rise", "Rise", "T200 O6 C8 D8 E8 F8 G8 A8 B8 >C4 R2", true},
    {"bounce", "Bounce", "T220 O6 G8 >C8 <G8 >E8 <G8 >G4 R2", true},
    {"pulse", "Pulse", "T240 O7 A8 R8 A8 R8 A8 R8 A8 R2.", true},
    {"waltz", "Waltz", "T180 O6 C4 E8 G8 G4 E4 G8 >C8 C4 <G4 R2", true},
};

/* Built-in apps' own notification sounds; the rest play the system's. */
static const struct {
    const char *app, *spec;
} k_app_default[] = {
    {"mail", "chime"},
    {"mesh", "chirp"},
};

static alertsnd_contact_fn s_contacts;

/* ---- Small helpers ---- */

static char *scratch(void)
{
    size_t size = 0;
    char *a = hal_alert_area(&size);
    return a && size >= HAL_ALERT_AREA_BYTES ? a + HAL_ALERT_SCRATCH_AT : NULL;
}

static bool starts(const char *s, const char *with)
{
    return strncmp(s, with, strlen(with)) == 0;
}

/* A manifest's sound name, or a file's: letters, digits and a few marks, no path. */
static bool name_ok(const char *s, int max)
{
    int n = (int)strlen(s);
    if (n < 1 || n > max || s[0] == '.' || s[0] == ' ') {
        return false;
    }
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == '/' || c == '\\' || c == ':' || c == '"') {
            return false;
        }
    }
    return true;
}

static int builtin_index(const char *spec)
{
    for (int i = 0; i < N(k_builtin); i++) {
        if (!strcmp(k_builtin[i].spec, spec)) {
            return i;
        }
    }
    return -1;
}

static bool is_card_app(const char *app)
{
    return app && app[0] && pkg_find(app) != NULL;
}

/* ---- The built-in sounds ---- */

int alertsnd_builtins(void)
{
    return N(k_builtin);
}

const char *alertsnd_builtin(int i, const char **title, bool *ring)
{
    if (i < 0 || i >= N(k_builtin)) {
        return NULL;
    }
    if (title) {
        *title = k_builtin[i].title;
    }
    if (ring) {
        *ring = k_builtin[i].ring;
    }
    return k_builtin[i].spec;
}

/* ---- Making what plays ---- */

static void finish_row(alertsnd_t *out, int kind)
{
    if (kind != ALERTSND_MESSAGE && out->n > 0) {
        if (out->t[out->n - 1].hz && out->n < HAL_TONES_MAX) {
            out->t[out->n++] = (hal_tone_t){0, RING_GAP_MS, false};
        }
        int ms = 0;
        for (int i = 0; i < out->n; i++) {
            ms += out->t[i].ms;
        }
        int len = kind == ALERTSND_ALARM ? ALARM_MS : RING_MS;
        out->times = ms > 0 ? (len + ms - 1) / ms : 1;
    } else {
        out->times = 1;
    }
}

static void standard(alertsnd_t *out, int kind)
{
    const hal_tone_t *t = kind == ALERTSND_RING    ? k_call
                          : kind == ALERTSND_ALARM ? k_alarm
                                                   : k_message;
    int n = kind == ALERTSND_RING ? N(k_call) : kind == ALERTSND_ALARM ? N(k_alarm) : N(k_message);
    memcpy(out->t, t, sizeof(hal_tone_t) * (size_t)n);
    out->n = n;
    out->times = 1;
    if (kind == ALERTSND_RING) {
        out->times = RING_MS / 2500; /* a round is 2.5 s */
    } else if (kind == ALERTSND_ALARM) {
        out->times = ALARM_MS / 1420; /* a round is 1.42 s */
    }
}

/* A tune into the row; false if it is not one (or has no notes). */
static bool from_tune(const char *text, int kind, alertsnd_t *out)
{
    tune_note_t notes[HAL_TONES_MAX];
    int n = tune_parse(text, notes, HAL_TONES_MAX);
    if (n == PDA_E_LIMIT) {
        n = HAL_TONES_MAX; /* a longer tune: its first notes */
    }
    if (n <= 0) {
        return false;
    }
    for (int i = 0; i < n; i++) {
        bool note = notes[i].hz && notes[i].vol;
        out->t[i] = (hal_tone_t){note ? notes[i].hz : 0, notes[i].ms, note};
    }
    out->n = n;
    finish_row(out, kind);
    return true;
}

/* A recording at path, with tune (or the standard sound) standing in for it. */
static bool from_wav(const char *path, const char *tune, int kind, alertsnd_t *out)
{
    if (alertwav_ms(path) == 0) {
        return false;
    }
    if (!tune || !tune[0] || !from_tune(tune, kind, out)) {
        standard(out, kind);
    }
    snprintf(out->wav, sizeof(out->wav), "%s", path);
    return true;
}

/* A sound the app lists: "sounds": {"NAME": "tune or file.wav", "NAME": {"tune": ..., "file":
 * ..., "title": ...}}. title (may be NULL) gets its name for showing. */
static bool app_sound(const char *app, const char *name, int kind, alertsnd_t *out, char *title,
                      int tcap)
{
    json_t j;
    char *buf = scratch();
    if (!buf || !is_card_app(app) || !name_ok(name, APP_NAME_MAX) ||
        !pkg_manifest_key(app, "sounds", &j) || !json_obj_begin(&j)) {
        return false;
    }
    char key[APP_NAME_MAX + 2];
    char *tune = buf, *file = buf + 1024;
    tune[0] = file[0] = '\0';
    bool found = false;
    if (title) {
        snprintf(title, (size_t)tcap, "%s", name);
    }
    while (!found && json_obj_key(&j, key, sizeof(key))) {
        if (strcmp(key, name) != 0) {
            json_skip(&j);
            continue;
        }
        found = true;
        if (json_peek(&j) == JSON_STR) {
            json_get_str(&j, tune, 1024);
            size_t n = strlen(tune);
            if (n > 4 && (!strcmp(tune + n - 4, ".wav") || !strcmp(tune + n - 4, ".WAV"))) {
                size_t m = n < 255 ? n : 255; /* the two halves of the scratch: never overlap */
                memcpy(file, tune, m);
                file[m] = '\0';
                tune[0] = '\0';
            }
        } else if (json_obj_begin(&j)) {
            char k[8];
            while (json_obj_key(&j, k, sizeof(k))) {
                if (!strcmp(k, "tune")) {
                    json_get_str(&j, tune, 1024);
                } else if (!strcmp(k, "file")) {
                    json_get_str(&j, file, 256);
                } else if (!strcmp(k, "title") && title) {
                    json_get_str(&j, title, (size_t)tcap);
                } else {
                    json_skip(&j);
                }
            }
        } else {
            json_skip(&j);
        }
    }
    if (!found || !out) {
        return found;
    }
    if (file[0] && !strstr(file, "..") && file[0] != '/') {
        char dir[HAL_FS_PATH_MAX], path[HAL_FS_PATH_MAX];
        pkg_dir(app, dir, sizeof(dir));
        if (snprintf(path, sizeof(path), "%s/%s", dir, file) < (int)sizeof(path) &&
            from_wav(path, tune, kind, out)) {
            return true;
        }
    }
    return tune[0] && from_tune(tune, kind, out);
}

static void file_path(const char *name, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s/%s.wav", ALERTSND_DIR, name);
}

static bool load(const char *app, const char *spec, int kind, alertsnd_t *out, int depth)
{
    memset(out, 0, sizeof(*out));
    if (!spec || !spec[0] || !strcmp(spec, "system")) {
        char sys[ALERTSND_SPEC];
        alertsnd_system(kind, sys, sizeof(sys));
        return depth < 2 && load("", sys, kind, out, depth + 1);
    }
    if (!strcmp(spec, "none") || !strcmp(spec, "vibrate")) {
        out->silent = true;
        out->vibrate = spec[0] == 'v';
        out->times = 1;
        return true;
    }
    int b = builtin_index(spec);
    bool ok = false;
    if (b == 0) {
        standard(out, kind);
        ok = true;
    } else if (b > 0) {
        ok = from_tune(k_builtin[b].tune, kind, out);
    } else if (starts(spec, "app:")) {
        ok = app_sound(app, spec + 4, kind, out, NULL, 0);
    } else if (starts(spec, "file:") && name_ok(spec + 5, ALERTSND_SPEC)) {
        char path[HAL_FS_PATH_MAX];
        file_path(spec + 5, path, sizeof(path));
        ok = from_wav(path, NULL, kind, out);
    }
    if (ok) {
        return true;
    }
    LOG_I(TAG, "'%s' is not there: the system's sound instead", spec);
    if (depth < 2) {
        return load("", "system", kind, out, depth + 1);
    }
    memset(out, 0, sizeof(*out));
    standard(out, kind);
    return true;
}

bool alertsnd_load(const char *app, const char *spec, int kind, alertsnd_t *out)
{
    if (kind != ALERTSND_RING && kind != ALERTSND_ALARM) {
        kind = ALERTSND_MESSAGE;
    }
    return load(app ? app : "", spec, kind, out, 0);
}

void alertsnd_title(const char *app, const char *spec, int kind, char *out, int cap)
{
    (void)kind;
    if (!spec || !spec[0]) {
        snprintf(out, (size_t)cap, "%s", tr("Default"));
    } else if (!strcmp(spec, "system")) {
        snprintf(out, (size_t)cap, "%s", tr("System sound"));
    } else if (!strcmp(spec, "none")) {
        snprintf(out, (size_t)cap, "%s", tr("None"));
    } else if (!strcmp(spec, "vibrate")) {
        snprintf(out, (size_t)cap, "%s", tr("Vibrate only"));
    } else if (builtin_index(spec) >= 0) {
        snprintf(out, (size_t)cap, "%s", tr(k_builtin[builtin_index(spec)].title));
    } else if (starts(spec, "app:")) {
        if (!app_sound(app ? app : "", spec + 4, ALERTSND_MESSAGE, NULL, out, cap)) {
            snprintf(out, (size_t)cap, "%s", spec + 4);
        }
    } else if (starts(spec, "file:")) {
        snprintf(out, (size_t)cap, "%s", spec + 5);
    } else {
        snprintf(out, (size_t)cap, "%s", spec);
    }
}

/* ---- System-wide choices ---- */

static const char *sys_key(int kind)
{
    return kind == ALERTSND_RING    ? "sound.ring"
           : kind == ALERTSND_ALARM ? "sound.alarm"
                                    : "sound.message";
}

void alertsnd_system(int kind, char *out, int cap)
{
    const char *v = cfg_get_str(sys_key(kind), "");
    if (!v[0] || !strcmp(v, "system") || starts(v, "app:")) {
        v = "standard";
    }
    snprintf(out, (size_t)cap, "%s", v);
}

void alertsnd_set_system(int kind, const char *spec)
{
    cfg_set_str(sys_key(kind), spec && strcmp(spec, "standard") != 0 ? spec : "");
    cfg_save();
}

/* ---- Apps ---- */

void alertsnd_app_default(const char *app, char *out, int cap)
{
    snprintf(out, (size_t)cap, "system");
    if (!app || !app[0]) {
        return;
    }
    for (int i = 0; i < N(k_app_default); i++) {
        if (!strcmp(k_app_default[i].app, app)) {
            snprintf(out, (size_t)cap, "%s", k_app_default[i].spec);
            return;
        }
    }
    json_t j;
    char name[APP_NAME_MAX + 2];
    if (is_card_app(app) && pkg_manifest_key(app, "notify_sound", &j) &&
        json_get_str(&j, name, sizeof(name)) && name_ok(name, APP_NAME_MAX)) {
        if (app_sound(app, name, ALERTSND_MESSAGE, NULL, NULL, 0)) {
            snprintf(out, (size_t)cap, "app:%s", name); /* its own, even named as one of ours */
        } else if (builtin_index(name) >= 0 || !strcmp(name, "none") ||
                   !strcmp(name, "vibrate")) {
            snprintf(out, (size_t)cap, "%s", name); /* one of the system's */
        }
    }
}

/* An app map file (the overrides, Do Not Disturb) into the scratch; its length, or -1. */
static int read_map(const char *path, char *buf, int cap)
{
    int n = fs_read_file(path, buf, cap - 1);
    if (n < 0) {
        return -1;
    }
    buf[n] = '\0';
    return n;
}

/* app's value in the map file at path; false: not there. */
static bool map_get(const char *path, const char *app, char *out, int cap)
{
    out[0] = '\0';
    char *buf = scratch();
    int n = buf && app && app[0] ? read_map(path, buf, SCRATCH_BYTES) : -1;
    if (n <= 0) {
        return false;
    }
    json_t j;
    char key[APP_KEY];
    json_init(&j, buf, (size_t)n);
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, app) && json_get_str(&j, out, (size_t)cap)) {
            return out[0] != '\0';
        }
        json_skip(&j);
    }
    return false;
}

bool alertsnd_app_override(const char *app, char *out, int cap)
{
    return map_get(ALERTSND_APPS_FILE, app, out, cap);
}

/* Writes the map file again with app's entry set to spec ("" leaves it out); app NULL:
 * empty. At most max entries. */
static void write_map(const char *path, int max, const char *app, const char *spec)
{
    char *buf = scratch();
    if (!buf) {
        return;
    }
    int n = app ? read_map(path, buf, SCRATCH_BYTES) : -1;
    fs_writer_t w;
    if (fs_writer_open(&w, path) != 0) {
        LOG_W(TAG, "%s could not be written", path);
        return;
    }
    fs_writer_puts(&w, "{");
    int count = 0;
    if (n > 0) {
        json_t j;
        char key[APP_KEY], val[ALERTSND_SPEC];
        json_init(&j, buf, (size_t)n);
        if (json_obj_begin(&j)) {
            while (json_obj_key(&j, key, sizeof(key))) {
                val[0] = '\0';
                if (json_peek(&j) != JSON_STR || !json_get_str(&j, val, sizeof(val))) {
                    json_skip(&j);
                }
                if (!strcmp(key, app) || !val[0] || count >= max - 1) {
                    continue;
                }
                fs_writer_puts(&w, count++ ? ",\n" : "\n");
                json_write_str(&w, key);
                fs_writer_puts(&w, ": ");
                json_write_str(&w, val);
            }
        }
    }
    if (app && spec && spec[0]) {
        fs_writer_puts(&w, count++ ? ",\n" : "\n");
        json_write_str(&w, app);
        fs_writer_puts(&w, ": ");
        json_write_str(&w, spec);
    }
    fs_writer_puts(&w, count ? "\n}\n" : "}\n");
    fs_writer_commit(&w);
}

void alertsnd_set_app_override(const char *app, const char *spec)
{
    if (!app || !app[0] || strlen(app) >= APP_KEY) {
        return;
    }
    char now[ALERTSND_SPEC];
    alertsnd_app_override(app, now, sizeof(now));
    if (!strcmp(now, spec ? spec : "")) {
        return;
    }
    write_map(ALERTSND_APPS_FILE, ALERTSND_APPS_MAX, app, spec);
    LOG_I(TAG, "%s's notifications: %s", app, spec && spec[0] ? spec : "its own sound");
}

void alertsnd_reset_apps(void)
{
    hal_fs_entry_t e;
    if (hal_fs_stat(ALERTSND_APPS_FILE, &e) >= 0) {
        write_map(ALERTSND_APPS_FILE, ALERTSND_APPS_MAX, NULL, NULL);
    }
}

/* ---- Do Not Disturb ---- */

static const char *const k_dnd[] = {"silent", "vibrate", "sound"}; /* ALERTSND_DND_* */

static int dnd_first(const char *app)
{
    return app && !strcmp(app, "clock") ? ALERTSND_DND_VIBRATE : ALERTSND_DND_SILENT;
}

int alertsnd_dnd(const char *app)
{
    char v[16];
    if (map_get(ALERTSND_DND_FILE, app, v, sizeof(v))) {
        for (int i = 0; i < N(k_dnd); i++) {
            if (!strcmp(v, k_dnd[i])) {
                return i;
            }
        }
    }
    return dnd_first(app);
}

void alertsnd_set_dnd(const char *app, int choice)
{
    if (!app || !app[0] || strlen(app) >= APP_KEY || choice < 0 || choice >= N(k_dnd) ||
        choice == alertsnd_dnd(app)) {
        return;
    }
    /* Its first choice is left out of the file. */
    write_map(ALERTSND_DND_FILE, ALERTSND_DND_MAX, app,
              choice == dnd_first(app) ? "" : k_dnd[choice]);
    LOG_I(TAG, "%s in Do Not Disturb: %s", app, k_dnd[choice]);
}

void alertsnd_reset_dnd(void)
{
    hal_fs_entry_t e;
    if (hal_fs_stat(ALERTSND_DND_FILE, &e) >= 0) {
        write_map(ALERTSND_DND_FILE, ALERTSND_DND_MAX, NULL, NULL);
    }
}

void alertsnd_for_app(const char *app, const char *asked, char *out, int cap)
{
    if (asked && !strcmp(asked, "none")) {
        snprintf(out, (size_t)cap, "none"); /* the app's quiet news stays quiet */
        return;
    }
    if (alertsnd_app_override(app, out, cap)) {
        return;
    }
    if (asked && asked[0] && name_ok(asked, APP_NAME_MAX)) {
        if (app_sound(app, asked, ALERTSND_MESSAGE, NULL, NULL, 0)) {
            snprintf(out, (size_t)cap, "app:%s", asked); /* the app's own first */
            return;
        }
        if (builtin_index(asked) >= 0) {
            snprintf(out, (size_t)cap, "%s", asked);
            return;
        }
    }
    alertsnd_app_default(app, out, cap);
}

int alertsnd_app_list(const char *app, char (*specs)[ALERTSND_SPEC], int cap)
{
    json_t j;
    int n = 0;
    if (!is_card_app(app) || !pkg_manifest_key(app, "sounds", &j) || !json_obj_begin(&j)) {
        return 0;
    }
    char key[APP_NAME_MAX + 2];
    while (json_obj_key(&j, key, sizeof(key))) {
        json_skip(&j);
        if (n < cap && name_ok(key, APP_NAME_MAX)) {
            snprintf(specs[n++], ALERTSND_SPEC, "app:%s", key);
        }
    }
    return n;
}

/* ---- The user's recordings ---- */

int alertsnd_files(char (*specs)[ALERTSND_SPEC], int cap)
{
    int dh = hal_fs_dir_open(ALERTSND_DIR);
    if (dh < 0) {
        return 0;
    }
    int n = 0;
    hal_fs_entry_t e;
    while (n < cap && hal_fs_dir_read(dh, &e) == 1) {
        size_t len = strlen(e.name);
        if (e.is_dir || len < 5 || len - 4 > ALERTSND_SPEC - 6 ||
            (strcmp(e.name + len - 4, ".wav") != 0 && strcmp(e.name + len - 4, ".WAV") != 0)) {
            continue;
        }
        e.name[len - 4] = '\0';
        if (!name_ok(e.name, ALERTSND_SPEC - 6)) {
            continue;
        }
        char spec[ALERTSND_SPEC];
        snprintf(spec, sizeof(spec), "file:%.*s", ALERTSND_SPEC - 6, e.name); /* fits: checked */
        int at = n++;                                                         /* in order of name */
        while (at > 0 && strcmp(specs[at - 1], spec) > 0) {
            memcpy(specs[at], specs[at - 1], ALERTSND_SPEC);
            at--;
        }
        memcpy(specs[at], spec, ALERTSND_SPEC);
    }
    hal_fs_dir_close(dh);
    return n;
}

/* ---- Contacts ---- */

void alertsnd_set_contacts(alertsnd_contact_fn fn)
{
    s_contacts = fn;
}

void alertsnd_contact(const char *number, int kind, char *out, int cap)
{
    out[0] = '\0';
    char ring[ALERTSND_SPEC] = "", text[ALERTSND_SPEC] = "";
    if (s_contacts && number && number[0] && s_contacts(number, ring, text, ALERTSND_SPEC)) {
        snprintf(out, (size_t)cap, "%s", kind == ALERTSND_RING ? ring : text);
    }
}
