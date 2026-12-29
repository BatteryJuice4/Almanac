/* test_alertsnd.c — os/alertsnd.c and its use in os/sounds.c: the built-in sounds, specs
 * that are not there, the system's choices, each app's sound and the user's choice for it, a
 * card app's own sounds, the user's recordings, contacts' ringtones and text tones. */
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/alertsnd.h"
#include "os/cfg.h"
#include "os/fs.h"
#include "os/part.h"
#include "os/pkg.h"
#include "os/sounds.h"
#include "os/tune.h"
#include "pda.h"
#include "test.h"
#include "test_data.h"

extern hal_tone_t g_fake_tones[HAL_TONES_MAX];
extern int g_fake_tones_n, g_fake_tones_times;

#define CHECK_STR(a, b)                                                                            \
    do {                                                                                           \
        if (strcmp((a), (b)) != 0) {                                                               \
            fprintf(stderr, "%s:%d: CHECK_STR failed: '%s' != '%s'\n", __FILE__, __LINE__, (a),    \
                    (b));                                                                          \
            g_test_failures++;                                                                     \
        }                                                                                          \
    } while (0)

static alertsnd_t s_a;

static void put(const char *path, const char *text)
{
    char dir[HAL_FS_PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", path);
    *strrchr(dir, '/') = '\0';
    fs_mkdirs(dir);
    CHECK_EQ(fs_write_file(path, text, (int)strlen(text)), 0);
}

/* A short 16-bit PCM WAV, mono, 8 kHz. */
static void put_wav(const char *path)
{
    uint8_t w[44 + 1600] = {0};
    uint32_t data = 1600;
    memcpy(w, "RIFF", 4);
    uint32_t riff = 36 + data;
    memcpy(w + 4, &riff, 4);
    memcpy(w + 8, "WAVEfmt ", 8);
    uint32_t v32 = 16;
    memcpy(w + 16, &v32, 4);
    uint16_t v16 = 1;
    memcpy(w + 20, &v16, 2); /* PCM */
    memcpy(w + 22, &v16, 2); /* mono */
    v32 = 8000;
    memcpy(w + 24, &v32, 4);
    v32 = 16000;
    memcpy(w + 28, &v32, 4);
    v16 = 2;
    memcpy(w + 32, &v16, 2);
    v16 = 16;
    memcpy(w + 34, &v16, 2);
    memcpy(w + 36, "data", 4);
    memcpy(w + 40, &data, 4);
    char dir[HAL_FS_PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", path);
    *strrchr(dir, '/') = '\0';
    fs_mkdirs(dir);
    CHECK_EQ(fs_write_file(path, (const char *)w, (int)sizeof(w)), 0);
}

static bool same_row(const alertsnd_t *a, const alertsnd_t *b)
{
    return a->n == b->n && a->times == b->times &&
           !memcmp(a->t, b->t, sizeof(hal_tone_t) * (size_t)a->n);
}

static const char *for_app(const char *app, const char *asked)
{
    static char spec[ALERTSND_SPEC];
    alertsnd_for_app(app, asked, spec, sizeof(spec));
    return spec;
}

static bool contacts(const char *number, char *ring, char *text, int cap)
{
    if (!strcmp(number, "+15550100")) {
        snprintf(ring, (size_t)cap, "rise");
        snprintf(text, (size_t)cap, "chirp");
        return true;
    }
    if (!strcmp(number, "+15550111")) {
        snprintf(ring, (size_t)cap, "none"); /* rings by vibrating only */
        text[0] = '\0';
        return true;
    }
    return false;
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    cfg_load();
    part_init();

    /* Every built-in sound is a tune that reads; ringtones ring on, the rest play once. */
    CHECK(alertsnd_builtins() >= 10);
    for (int i = 0; i < alertsnd_builtins(); i++) {
        const char *title;
        bool ring;
        const char *spec = alertsnd_builtin(i, &title, &ring);
        CHECK(spec && title && title[0]);
        CHECK(alertsnd_load("", spec, ring ? ALERTSND_RING : ALERTSND_MESSAGE, &s_a));
        CHECK(!s_a.silent && s_a.n > 0 && s_a.n <= HAL_TONES_MAX && !s_a.wav[0]);
        CHECK(ring ? s_a.times > 1 : s_a.times == 1);
        CHECK(!ring || s_a.t[s_a.n - 1].hz == 0); /* a gap before it rings again */
    }
    CHECK(alertsnd_builtin(alertsnd_builtins(), NULL, NULL) == NULL);

    /* "standard" is the old pair; "", "system" the system's, which is it at first. */
    CHECK(alertsnd_load("", "standard", ALERTSND_MESSAGE, &s_a) && s_a.n == 3);
    CHECK(alertsnd_load("", "standard", ALERTSND_RING, &s_a) && s_a.n == 8 && s_a.times == 40);
    alertsnd_t std;
    alertsnd_load("", "standard", ALERTSND_MESSAGE, &std);
    CHECK(alertsnd_load("", "", ALERTSND_MESSAGE, &s_a) && same_row(&s_a, &std));
    CHECK(alertsnd_load("", "system", ALERTSND_MESSAGE, &s_a) && same_row(&s_a, &std));
    CHECK(alertsnd_load("", "none", ALERTSND_MESSAGE, &s_a) && s_a.silent && s_a.n == 0);
    CHECK(!s_a.vibrate);
    CHECK(alertsnd_load("", "vibrate", ALERTSND_ALARM, &s_a) && s_a.silent && s_a.vibrate);

    /* Not there, or not a name: the system's sound instead. */
    CHECK(alertsnd_load("", "file:Missing", ALERTSND_MESSAGE, &s_a) && same_row(&s_a, &std));
    CHECK(alertsnd_load("", "file:../x", ALERTSND_MESSAGE, &s_a) && same_row(&s_a, &std));
    CHECK(alertsnd_load("", "app:ping", ALERTSND_MESSAGE, &s_a) && same_row(&s_a, &std));
    CHECK(alertsnd_load("", "nonsense", ALERTSND_MESSAGE, &s_a) && same_row(&s_a, &std));

    /* The system's choice. */
    char spec[ALERTSND_SPEC], title[ALERTSND_TITLE];
    alertsnd_set_system(ALERTSND_MESSAGE, "chime");
    alertsnd_system(ALERTSND_MESSAGE, spec, sizeof(spec));
    CHECK_STR(spec, "chime");
    alertsnd_system(ALERTSND_RING, spec, sizeof(spec));
    CHECK_STR(spec, "standard");
    alertsnd_t chime;
    alertsnd_load("", "chime", ALERTSND_MESSAGE, &chime);
    CHECK(alertsnd_load("", "system", ALERTSND_MESSAGE, &s_a) && same_row(&s_a, &chime));
    CHECK(alertsnd_load("", "file:Missing", ALERTSND_MESSAGE, &s_a) && same_row(&s_a, &chime));
    alertsnd_set_system(ALERTSND_MESSAGE, "app:x"); /* never an app's */
    alertsnd_system(ALERTSND_MESSAGE, spec, sizeof(spec));
    CHECK_STR(spec, "standard");
    alertsnd_set_system(ALERTSND_MESSAGE, "standard");
    CHECK_STR(cfg_get_str("sound.message", "?"), "");

    /* Names shown. */
    alertsnd_title("", "chime", ALERTSND_MESSAGE, title, sizeof(title));
    CHECK_STR(title, "Chime");
    alertsnd_title("", "none", ALERTSND_MESSAGE, title, sizeof(title));
    CHECK_STR(title, "None");
    alertsnd_title("", "file:My song", ALERTSND_MESSAGE, title, sizeof(title));
    CHECK_STR(title, "My song");

    /* A long tune: its first notes. */
    char tune[400] = "T255 O7 ";
    for (int i = 0; i < 90; i++) {
        strcat(tune, "C32");
    }
    tune_note_t notes[HAL_TONES_MAX];
    CHECK_EQ(tune_parse(tune, notes, HAL_TONES_MAX), PDA_E_LIMIT);
    CHECK_EQ(tune_parse("O9 C", notes, HAL_TONES_MAX), PDA_E_INVAL);

    /* Each app's sound: the built-in table, else the system's; the user's choice wins, "" puts
     * it back to the app's own, and an app's "none" stays quiet. */
    CHECK_STR(for_app("mail", NULL), "chime");
    CHECK_STR(for_app("memo", NULL), "system");
    CHECK_STR(for_app("memo", "drop"), "drop"); /* one of ours, by name */
    CHECK_STR(for_app("memo", "../x"), "system");
    CHECK(!alertsnd_app_override("mail", spec, sizeof(spec)));
    alertsnd_set_app_override("mail", "drop");
    alertsnd_set_app_override("memo", "system");
    CHECK(alertsnd_app_override("mail", spec, sizeof(spec)));
    CHECK_STR(spec, "drop");
    CHECK_STR(for_app("mail", NULL), "drop");
    CHECK_STR(for_app("mail", "knock"), "drop");
    CHECK_STR(for_app("mail", "none"), "none");
    CHECK_STR(for_app("memo", NULL), "system");
    alertsnd_set_app_override("mail", "");
    CHECK_STR(for_app("mail", NULL), "chime");
    CHECK(alertsnd_app_override("memo", spec, sizeof(spec)));
    alertsnd_set_app_override("a-card-app-id-of-24-char", "trill"); /* the longest id */
    CHECK_STR(for_app("a-card-app-id-of-24-char", NULL), "trill");
    alertsnd_reset_apps();
    CHECK(!alertsnd_app_override("memo", spec, sizeof(spec)));
    CHECK(!alertsnd_app_override("a-card-app-id-of-24-char", spec, sizeof(spec)));

    /* A card app's own sounds: a tune, a WAV in its package with a tune for the buzzer, its
     * default, named like one of ours (its own wins). */
    put("/sd/PDA/apps/bells.pda/manifest.json",
        "{\"name\": \"Bells\", \"version\": \"1\", \"api\": 1,"
        " \"sounds\": {\"ping\": \"T240 O7 E16 B8\","
        " \"ding\": {\"file\": \"sounds/ding.wav\", \"tune\": \"O6 C8 G4\", \"title\": \"Ding\"},"
        " \"bad\": {\"file\": \"../../contacts.vcf\"}},"
        " \"notify_sound\": \"ping\"}");
    put("/sd/PDA/apps/bells.pda/main.lua", "return {}");
    put_wav("/sd/PDA/apps/bells.pda/sounds/ding.wav");
    pkg_scan();
    CHECK(pkg_find("bells") != NULL);
    CHECK_STR(for_app("bells", NULL), "app:ping");
    CHECK_STR(for_app("bells", "ding"), "app:ding");
    CHECK_STR(for_app("bells", "chime"), "chime");
    CHECK_STR(for_app("bells", "gone"), "app:ping");
    char specs[8][ALERTSND_SPEC];
    CHECK_EQ(alertsnd_app_list("bells", specs, 8), 3);
    CHECK_STR(specs[0], "app:ping");
    CHECK_STR(specs[1], "app:ding");
    CHECK(alertsnd_load("bells", "app:ping", ALERTSND_MESSAGE, &s_a) && s_a.n == 2 && !s_a.wav[0]);
    CHECK(alertsnd_load("bells", "app:ding", ALERTSND_MESSAGE, &s_a) && s_a.n == 2);
    CHECK_STR(s_a.wav, "/sd/PDA/apps/bells.pda/sounds/ding.wav");
    CHECK(alertsnd_load("bells", "app:bad", ALERTSND_MESSAGE, &s_a) && same_row(&s_a, &std));
    alertsnd_title("bells", "app:ding", ALERTSND_MESSAGE, title, sizeof(title));
    CHECK_STR(title, "Ding");
    alertsnd_title("bells", "app:ping", ALERTSND_MESSAGE, title, sizeof(title));
    CHECK_STR(title, "ping");
    alertsnd_app_default("bells", spec, sizeof(spec));
    CHECK_STR(spec, "app:ping");
    CHECK(alertsnd_load("memo", "app:ping", ALERTSND_MESSAGE, &s_a) && same_row(&s_a, &std));

    /* The user's recordings, by name; anything else in the folder is left out. */
    put_wav(ALERTSND_DIR "/Doorbell.wav");
    put_wav(ALERTSND_DIR "/Alarm clock.WAV");
    put(ALERTSND_DIR "/notes.txt", "not a sound");
    put(ALERTSND_DIR "/broken.wav", "RIFF");
    CHECK_EQ(alertsnd_files(specs, 8), 3);
    CHECK_STR(specs[0], "file:Alarm clock");
    CHECK_STR(specs[1], "file:Doorbell");
    CHECK(alertsnd_load("", "file:Doorbell", ALERTSND_RING, &s_a));
    CHECK_STR(s_a.wav, ALERTSND_DIR "/Doorbell.wav");
    CHECK(s_a.n == 8); /* the standard ring stands in for it */
    CHECK(alertsnd_load("", "file:broken", ALERTSND_MESSAGE, &s_a) && !s_a.wav[0]);

    /* Contacts: a text plays the contact's text tone, a call its ringtone. */
    char c[ALERTSND_SPEC];
    alertsnd_contact("+15550100", ALERTSND_RING, c, sizeof(c));
    CHECK_STR(c, ""); /* no lookup yet */
    alertsnd_set_contacts(contacts);
    alertsnd_contact("+15550100", ALERTSND_RING, c, sizeof(c));
    CHECK_STR(c, "rise");
    alertsnd_contact("+15550100", ALERTSND_MESSAGE, c, sizeof(c));
    CHECK_STR(c, "chirp");
    alertsnd_contact("+19990000", ALERTSND_MESSAGE, c, sizeof(c));
    CHECK_STR(c, "");

    snd_text("messages", "+15550100");
    CHECK_STR(snd_last_sound(), "chirp");
    snd_stop();
    snd_text("messages", "+15550111"); /* no text tone: the app's, the system's */
    CHECK_STR(snd_last_sound(), "standard");
    snd_stop();
    alertsnd_set_app_override("messages", "knock");
    snd_text("messages", "+15550111");
    CHECK_STR(snd_last_sound(), "knock");
    snd_stop();
    snd_text("messages", "+15550100"); /* the contact's still first */
    CHECK_STR(snd_last_sound(), "chirp");
    snd_stop();

    snd_ring_from("+15550100");
    CHECK_STR(snd_last_sound(), "rise");
    CHECK(g_fake_tones_n > 0 && g_fake_tones_times > 1);
    snd_ring(false);
    CHECK_EQ(g_fake_tones_n, 0);
    snd_ring_from("+15550111"); /* "none": not heard, not felt (2026-12-29) */
    CHECK_STR(snd_last_sound(), "none");
    CHECK_EQ(g_fake_tones_n, 0);
    snd_ring(false);
    snd_ring_from("+19990000"); /* no contact: the system's ringtone */
    CHECK_STR(snd_last_sound(), "standard");
    snd_ring(false);

    /* A preview plays one round, even of a ringtone. */
    snd_try_sound("", "marimba", ALERTSND_RING);
    CHECK_STR(snd_last_sound(), "marimba");
    CHECK_EQ(g_fake_tones_times, 1);
    snd_stop();

    /* Alarms (2026-12-28): the standard beeps for about 85 s, any tune repeated as long,
     * the system's choice. */
    CHECK(alertsnd_load("", "standard", ALERTSND_ALARM, &s_a) && s_a.n == 6 && s_a.times == 59);
    CHECK(alertsnd_load("", "chime", ALERTSND_ALARM, &s_a) && s_a.times > 20);
    CHECK(s_a.t[s_a.n - 1].hz == 0); /* a pause before it starts again */
    alertsnd_system(ALERTSND_ALARM, spec, sizeof(spec));
    CHECK_STR(spec, "standard");
    snd_alarm("clock", "");
    CHECK_STR(snd_last_sound(), "standard");
    CHECK(g_fake_tones_n == 6 && g_fake_tones_times == 59);
    snd_stop();
    alertsnd_set_system(ALERTSND_ALARM, "waltz");
    CHECK_STR(cfg_get_str("sound.alarm", ""), "waltz");
    snd_alarm("clock", "");
    CHECK_STR(snd_last_sound(), "waltz");
    snd_stop();
    snd_alarm("clock", "rise"); /* an event's own */
    CHECK_STR(snd_last_sound(), "rise");
    snd_stop();
    snd_alarm("clock", "file:Doorbell"); /* on a buzzer: the standard alarm stands in */
    CHECK_STR(snd_last_sound(), "file:Doorbell");
    CHECK(g_fake_tones_n == 6);
    snd_stop();
    snd_play(PDA_SOUND_ALARM); /* an alarm with no sound named: the system's */
    CHECK_STR(snd_last_sound(), "waltz");
    snd_stop();
    alertsnd_set_system(ALERTSND_ALARM, "standard");

    /* pda_sound's message is the app's notification sound (revision 71). */
    snd_notify("bells", NULL);
    CHECK_STR(snd_last_sound(), "app:ping");
    snd_stop();
    snd_notify("bells", "none");
    CHECK_STR(snd_last_sound(), "none");
    snd_stop();
    TEST_MAIN_END();
}
