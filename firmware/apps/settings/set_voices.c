/*
 * set_voices — Settings ▸ Voices: the voices that read aloud (os/speech.h). Each of SVOX Pico's
 * six languages can be downloaded to the card's PDA/voices or deleted; Japanese (os/speech_ja.c,
 * 104 MB with its dictionary) is copied there from a computer (tools/getvoices.py makes it) and
 * can be deleted here. The reading voice and
 * speed are chosen here (the settings "reader.voice" and "speech.speed", which Reader, Bible
 * and every app reading aloud use), and Listen plays a sample.
 *
 * The files come from the Pico sources at a fixed commit (as tools/getvoices.py fetches them)
 * and are checked against their SHA-256 before they are kept, so a damaged or changed file is
 * never used. Each is downloaded as name.part and renamed once it checks out.
 */
#include <stdio.h>
#include <string.h>

#include "apps/settings/set_pages.h"
#include "apps/settings/settings.h"
#include "hal.h"
#include "os/air.h"
#include "os/cfg.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/speech.h"
#include "os/speech_ja.h"
#include "os/store.h"
#include "os/tr.h"
#include "pda.h"
#include "ui/form.h"
#include "ui/theme.h"

#define TAG "voices"

/* Where the voices come from: the same files and commit as tools/getvoices.py. */
#define VOICE_URL                                                                                 \
    "https://raw.githubusercontent.com/naggety/picotts/21089d223e177ba3cb7e385db8613a093dff74b5/" \
    "pico/lang/"
#define VOICE_FILE_MAX (2 * 1024 * 1024)

typedef struct {
    const char *tag;
    const char *file[2]; /* text analysis, sound */
    const char *sha[2];  /* their SHA-256 */
    uint32_t bytes;      /* both together */
} voice_dl_t;

static const voice_dl_t k_dl[SPEECH_VOICES] = {
    {"en-US",
     {"en-US_ta.bin", "en-US_lh0_sg.bin"},
     {"3a2a4d23de2a44dbbff50f69dcb9486be53b6d0a871d77cdc35f45c3e25e82aa",
      "d6946526696d9eb085f7b23b1fbdf7a9986caca658b645e9eb73c6514fd4789d"},
     650668 + 777396},
    {"en-GB",
     {"en-GB_ta.bin", "en-GB_kh0_sg.bin"},
     {"57998f6423236dea25cd572a73b13f371e64155840e31b571eba7fca0b521b7e",
      "8f9f5d13a920a9f3371517178d42ce89b835f1e587760c2db280beb593c388fa"},
     412248 + 584436},
    {"de-DE",
     {"de-DE_ta.bin", "de-DE_gl0_sg.bin"},
     {"df292826754713d5efb6c95d60582c17753e95856b4c735c3150db722b2c218a",
      "39147b816d08bbbe64b23797804cf691a761ab73a7689ca9e2b6f87ace722654"},
     440732 + 634996},
    {"es-ES",
     {"es-ES_ta.bin", "es-ES_zl0_sg.bin"},
     {"b18c60baf249466bf8785d333d8cb4cf1f6b62e5545986f621c66568f1851961",
      "82e724d3c788767ec95f0d22b0ab738e677ad397f26ec0bbbf2c07aafdf29000"},
     256744 + 605280},
    {"fr-FR",
     {"fr-FR_ta.bin", "fr-FR_nk0_sg.bin"},
     {"d9da5eb3cd7aac7071ab8ff7fee8d716f58572ee5393c1f0a8db946d6bf32f97",
      "85e2d63cf9f5522ea2a483d25ddd1cb0c6bfeecc39c92884aecfe7d3f179837a"},
     381936 + 833236},
    {"it-IT",
     {"it-IT_ta.bin", "it-IT_cm0_sg.bin"},
     {"9b243c3470660293691d0d4e000901d7c5d0fa71976b33986e92e93a860ade33",
      "c48be4dc1f5a3c77a3dc4c8a457949b69bc433d674fac4fac91d49c01770e7e4"},
     252044 + 628268},
    /* Japanese: not downloaded here (no sha): copied from a computer */
    {SJA_TAG, {SJA_DIC, SJA_VOICE}, {NULL, NULL}, 107143520 + 1169264},
};

static bool can_download(int i)
{
    return k_dl[i].sha[0] != NULL;
}

/* A sentence in each language, for Listen. */
static const char *sample(const char *tag)
{
    switch (tag[0]) {
    case 'd':
        return "So klinge ich, wenn ich Ihnen vorlese.";
    case 'e':
        return tag[1] == 's' ? "Así sueno cuando te leo en voz alta."
                             : "This is how I sound when I read aloud to you.";
    case 'f':
        return "Voici ma voix quand je vous lis un texte.";
    case 'i':
        return "Ecco come suono quando ti leggo ad alta voce.";
    case 'j':
        return "これが、私が読み上げるときの声です。";
    }
    return "";
}

static bool installed(int i)
{
    const char *have[SPEECH_VOICES];
    int n = speech_voices(have, SPEECH_VOICES);
    for (int k = 0; k < n; k++) {
        if (!strcmp(have[k], k_dl[i].tag)) {
            return true;
        }
    }
    return false;
}

/* ---- The page ------------------------------------------------------------------------- */

enum { V_WHAT = 1, V_LIST, V_VOICE_L, V_VOICE, V_SPEED_L, V_SPEED, V_DONE, V_LISTEN, V_SPEAK };

static char s_rows[SPEECH_VOICES][64];
static const char *s_row_items[SPEECH_VOICES];
static ui_list_t s_list = {s_row_items, SPEECH_VOICES, -1, 0, NULL};

static const char *s_voice_items[SPEECH_VOICES + 1];
static const char *s_voice_tags[SPEECH_VOICES + 1]; /* "" for automatic */
static ui_list_t s_voice_list = {s_voice_items, 1, 0, 0, NULL};

static const char *const k_speed_names[] = {"Slow", "Normal", "Fast", "Very Fast"};
static const int k_speeds[] = {75, 100, 130, 160};
static ui_list_t s_speed_list = {k_speed_names, 4, 1, 0, NULL};

static ui_widget_t s_w[] = {
    {V_WHAT, UI_LABEL, 0, {6, 20, 228, 24},
     "Voices read books and Bibles aloud. Tap a language to download or delete its voice.",
     &ui_font_small, 0, NULL, UI_A_WIDE, UI_S_LABEL_WRAP},
    {V_LIST, UI_LIST, 0, {6, 46, 228, SPEECH_VOICES * 16 + 2}, NULL, NULL, 0, &s_list, UI_A_WIDE},
    {V_VOICE_L, UI_LABEL, UI_F_RIGHT, {4, 166, 96, 16}, "Reading voice:", &ui_font_bold, 0, NULL},
    {V_VOICE, UI_POPUP, 0, {104, 166, 130, 16}, "", NULL, 0, &s_voice_list},
    {V_SPEED_L, UI_LABEL, UI_F_RIGHT, {4, 190, 96, 16}, "Speed:", &ui_font_bold, 0, NULL},
    {V_SPEED, UI_POPUP, 0, {104, 190, 130, 16}, "", NULL, 0, &s_speed_list},
    {V_DONE, UI_BUTTON, 0, {6, 218, 44, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {V_LISTEN, UI_BUTTON, 0, {56, 218, 54, 16}, "Listen", NULL, 0, NULL, UI_A_BOTTOM},
    {V_SPEAK, UI_BUTTON, 0, {136, 218, 98, 16}, "Speak Aloud...", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
};
static ui_form_t s_form = {.title = "Voices", .widgets = s_w, .count = (int)(sizeof(s_w) / sizeof(s_w[0]))};

static void voices_show(void)
{
    const char *chosen = cfg_get_str("reader.voice", "");
    int nv = 0;
    s_voice_items[nv] = "Automatic";
    s_voice_tags[nv++] = "";
    s_voice_list.sel = 0;
    for (int i = 0; i < SPEECH_VOICES; i++) {
        const char *name = tr(speech_voice_name(k_dl[i].tag));
        if (installed(i)) {
            snprintf(s_rows[i], sizeof(s_rows[i]), tr("%s - on the card"), name);
            if (!strcmp(chosen, k_dl[i].tag)) {
                s_voice_list.sel = (int16_t)nv;
            }
            s_voice_items[nv] = speech_voice_name(k_dl[i].tag);
            s_voice_tags[nv++] = k_dl[i].tag;
        } else if (!can_download(i)) {
            snprintf(s_rows[i], sizeof(s_rows[i]), tr("%s - copy from a computer"), name);
        } else {
            unsigned tenths = (unsigned)((k_dl[i].bytes + 52428) / 104858); /* MB, a decimal */
            snprintf(s_rows[i], sizeof(s_rows[i]), tr("%s - %u.%u MB to download"), name,
                     tenths / 10, tenths % 10);
        }
        s_row_items[i] = s_rows[i];
    }
    s_voice_list.count = (int16_t)nv;
    ui_form_get(&s_form, V_VOICE)->text = s_voice_items[s_voice_list.sel];
    int speed = (int)cfg_get_int("speech.speed", 100);
    s_speed_list.sel = 1;
    for (int i = 0; i < 4; i++) {
        if (k_speeds[i] == speed) {
            s_speed_list.sel = (int16_t)i;
        }
    }
    ui_form_get(&s_form, V_SPEED)->text = k_speed_names[s_speed_list.sel];
    ui_form_get(&s_form, V_LISTEN)->flags = nv > 1 ? 0 : UI_F_HIDDEN;
    s_list.sel = -1;
    s_form.track = -1;
    ui_form_draw(&s_form);
}

/* ---- Downloading ---------------------------------------------------------------------- */

static void hex(const uint8_t *d, char out[65])
{
    for (int i = 0; i < 32; i++) {
        snprintf(out + i * 2, 3, "%02x", d[i]);
    }
}

/* One file of voice i into PDA/voices, checked. False with why in err ("" if cancelled). */
static bool get_file(store_get_t *g, int i, int f, char *err, int errcap)
{
    char url[160], path[HAL_FS_PATH_MAX], part[HAL_FS_PATH_MAX + 8], what[64];
    snprintf(url, sizeof(url), VOICE_URL "%s", k_dl[i].file[f]);
    snprintf(path, sizeof(path), SPEECH_DIR "/%s", k_dl[i].file[f]);
    snprintf(part, sizeof(part), "%s.part", path);
    if (!store_get(g, url, NULL, 0, part, VOICE_FILE_MAX)) {
        snprintf(err, (size_t)errcap, "%s", tr(g->error));
        return false;
    }
    const char *name = tr(speech_voice_name(k_dl[i].tag));
    evt_t e;
    while (g->state == STORE_GET_BUSY) {
        if (!ui_modal_get(&e, 100)) {
            store_get_cancel(g);
            break;
        }
        if (store_get_handle(g, &e)) {
            snprintf(what, sizeof(what), tr("%s: %d KB"), name, store_get_bytes(g) / 1024);
            ui_progress_draw(-1, what);
            continue;
        }
        if (e.type == EVT_NIL) {
            store_get_tick(g);
        } else {
            ui_progress_event(&e);
        }
        if (ui_progress_cancelled()) {
            store_get_cancel(g);
            break;
        }
    }
    if (g->state != STORE_GET_DONE) {
        if (!ui_progress_cancelled()) {
            snprintf(err, (size_t)errcap, "%s", g->error[0] ? tr(g->error) : tr("Couldn't download the voice."));
        }
        hal_fs_remove(part);
        return false;
    }
    char got[65];
    hex(g->digest, got);
    if (strcmp(got, k_dl[i].sha[f])) {
        LOG_W(TAG, "%s: SHA-256 %s", k_dl[i].file[f], got);
        snprintf(err, (size_t)errcap, "%s", tr("The download was damaged. Try again."));
        hal_fs_remove(part);
        return false;
    }
    hal_fs_remove(path);
    if (hal_fs_rename(part, path) < 0) {
        snprintf(err, (size_t)errcap, "%s", tr("Can't write to the SD card."));
        hal_fs_remove(part);
        return false;
    }
    return true;
}

static void download(int i)
{
    if (air_on()) {
        ui_alert(UI_ALERT_INFO, "Voices", "Airplane mode is on.", "OK");
        return;
    }
    if (hal_wifi_state() != HAL_WIFI_CONNECTED) {
        ui_alert(UI_ALERT_INFO, "Voices", "Not connected to Wi-Fi.", "OK");
        return;
    }
    fs_mkdirs(SPEECH_DIR);
    size_t mark = os_app_heap_mark();
    store_get_t *g = os_app_alloc_raw(sizeof(store_get_t));
    char err[96] = "";
    bool ok = false;
    if (!g) {
        snprintf(err, sizeof(err), "%s", tr("Not enough memory."));
    } else {
        ui_progress_open(tr("Voices"), tr("Downloading..."));
        ok = get_file(g, i, 0, err, sizeof(err)) && get_file(g, i, 1, err, sizeof(err));
        ui_progress_close();
    }
    os_app_heap_release(mark);
    if (!ok) {
        char path[HAL_FS_PATH_MAX];
        snprintf(path, sizeof(path), SPEECH_DIR "/%s", k_dl[i].file[0]);
        hal_fs_remove(path); /* half a voice is no voice */
        if (err[0]) {
            ui_alert(UI_ALERT_ERROR, "Voices", err, "OK");
        }
    }
}

static void delete_voice(int i)
{
    char msg[160];
    snprintf(msg, sizeof(msg),
             can_download(i) ? tr("Delete the %s voice? You can download it again.")
                             : tr("Delete the %s voice? To add it again, copy it from a computer."),
             tr(speech_voice_name(k_dl[i].tag)));
    if (ui_alert(UI_ALERT_CONFIRM, "Voices", msg, "Delete|Cancel") != 0) {
        return;
    }
    speech_close(); /* it may be the one loaded */
    for (int f = 0; f < 2; f++) {
        char path[HAL_FS_PATH_MAX];
        snprintf(path, sizeof(path), SPEECH_DIR "/%s", k_dl[i].file[f]);
        hal_fs_remove(path);
    }
    if (!strcmp(cfg_get_str("reader.voice", ""), k_dl[i].tag)) {
        cfg_set_str("reader.voice", "");
        cfg_save();
    }
}

/* Listen: a sentence in the reading voice at the reading speed. */
static void listen(void)
{
    const char *tag = s_voice_tags[s_voice_list.sel];
    if (!tag[0]) {
        tag = speech_voice_for_user();
    }
    if (!tag) {
        return;
    }
    speech_close(); /* the voice chosen, freshly */
    int err = speech_open(tag);
    if (err != SPEECH_OK) {
        ui_alert(UI_ALERT_ERROR, "Read Aloud", speech_err_text(err), "OK");
        return;
    }
    speech_set_speed((int)cfg_get_int("speech.speed", 100));
    const char *t = sample(tag); /* in its own language */
    speech_say(t, (int)strlen(t), 0);
}

static void voices_handle(const evt_t *e)
{
    if (e->type == EVT_REDRAW) {
        voices_show();
        return;
    }
    if (e->type == EVT_SPEECH) {
        return; /* Listen's sentence: nothing to follow */
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_LST_SELECT && e->ctl.id == V_LIST && e->ctl.value >= 0 &&
        e->ctl.value < SPEECH_VOICES) {
        int i = e->ctl.value;
        if (installed(i)) {
            delete_voice(i);
        } else if (!can_download(i)) {
            ui_alert(UI_ALERT_INFO, "Voices",
                     "This voice is too big to download here. To add it, copy it from a computer to "
                     "PDA/voices on the SD card.",
                     "OK");
        } else {
            char msg[120];
            unsigned tenths = (unsigned)((k_dl[i].bytes + 52428) / 104858);
            snprintf(msg, sizeof(msg), tr("Download the %s voice? It takes %u.%u MB on the SD card."),
                     tr(speech_voice_name(k_dl[i].tag)), tenths / 10, tenths % 10);
            if (ui_alert(UI_ALERT_CONFIRM, "Voices", msg, "Download|Cancel") == 0) {
                download(i);
            }
        }
        voices_show();
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == V_VOICE && e->ctl.value >= 0 &&
               e->ctl.value < s_voice_list.count) {
        cfg_set_str("reader.voice", s_voice_tags[e->ctl.value]);
        cfg_save();
        voices_show();
    } else if (e->type == EVT_POPUP_SELECT && e->ctl.id == V_SPEED && e->ctl.value >= 0 &&
               e->ctl.value < 4) {
        cfg_set_int("speech.speed", k_speeds[e->ctl.value]);
        cfg_save();
        speech_set_speed(k_speeds[e->ctl.value]);
        voices_show();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == V_LISTEN) {
        listen();
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == V_SPEAK) {
        os_switch_app(&speak_app);
    } else if (e->type == EVT_CTL_SELECT && e->ctl.id == V_DONE) {
        os_switch_app(&settings_app);
    }
}

const os_app_t voices_app = {
    .name = "setvoices",
    .title = "Voices",
    .start = voices_show,
    .handle = voices_handle,
    .flags = OS_APP_HIDDEN,
    .categories = PDA_CAT_SYSTEM,
};
