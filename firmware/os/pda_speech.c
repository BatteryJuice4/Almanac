/*
 * pda_speech.c — pda.h revision 75: card apps read text aloud with the OS's voices
 * (os/speech.h, SVOX Pico, as Reader's Read Aloud). The voice's memory comes from the app's
 * own allocator (pda_malloc), so closing it gives it back whatever the app took since. Only
 * while the app is open: it closes when the app stops. Untested on hardware.
 */
#include "os/pda_speech.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "os/cfg.h"
#include "os/os.h"
#include "os/pda_rt.h"
#include "os/speech.h"

static bool s_mine; /* the running card app opened the voice */
static int s_speed; /* the app's speed, 0: the user's setting */

int pda_speech_voice(int index, char *tag, int cap)
{
    const char *have[SPEECH_VOICES];
    int n = speech_voices(have, SPEECH_VOICES);
    if (!tag || cap < 1 || index < 0) {
        return PDA_E_INVAL;
    }
    if (index >= n) {
        return PDA_E_NOENT;
    }
    if ((int)strlen(have[index]) >= cap) {
        return PDA_E_INVAL;
    }
    snprintf(tag, (size_t)cap, "%s", have[index]);
    return PDA_OK;
}

/* The voice for `want`: NULL or "" the user's (Reader's choice, else their language's); a
 * language alone ("es") that language's, the user's choice first if it is one. */
static const char *pick(const char *want)
{
    const char *have[SPEECH_VOICES];
    int n = speech_voices(have, SPEECH_VOICES);
    const char *chosen = cfg_get_str("reader.voice", "");
    const char *mine = NULL;
    for (int i = 0; i < n; i++) {
        if (!strcasecmp(have[i], chosen)) {
            mine = have[i];
        }
    }
    if (!want || !want[0]) {
        return mine ? mine : speech_voice_for_user();
    }
    size_t wl = strlen(want);
    bool lang_only = !strchr(want, '-');
    if (mine && (lang_only ? !strncasecmp(mine, want, wl) && mine[wl] == '-' : !strcasecmp(mine, want))) {
        return mine;
    }
    for (int i = 0; i < n; i++) {
        if (lang_only ? !strncasecmp(have[i], want, wl) && have[i][wl] == '-' : !strcasecmp(have[i], want)) {
            return have[i];
        }
    }
    return NULL;
}

int pda_speech_open(const char *tag)
{
    if (os_background()) {
        return PDA_E_DENIED;
    }
    const char *v = pick(tag);
    if (!v) {
        return PDA_E_NOENT;
    }
    s_mine = true;
    int err = speech_open_in(v, pda_malloc, pda_free);
    if (err != SPEECH_OK) {
        s_mine = false;
        return err == SPEECH_NO_VOICE ? PDA_E_NOENT : err == SPEECH_NO_MEMORY ? PDA_E_NOMEM : PDA_E_FORMAT;
    }
    speech_set_speed(pda_speech_speed(0));
    return PDA_OK;
}

void pda_speech_close(void)
{
    if (s_mine) {
        speech_close();
        s_mine = false;
    }
}

int pda_speech_say(const char *text, int len, int tag)
{
    if (!s_mine || !speech_is_open()) {
        return PDA_E_NOENT;
    }
    if (!text || len < 0 || tag < 0 || tag > 32767) {
        return PDA_E_INVAL;
    }
    return speech_say(text, len, (uint32_t)tag) ? PDA_OK : PDA_E_BUSY;
}

void pda_speech_stop(void)
{
    if (s_mine) {
        speech_stop();
    }
}

int pda_speech_queued(void)
{
    return s_mine ? speech_queued() : 0;
}

int pda_speech_speed(int percent)
{
    if (percent != 0 && (percent < 50 || percent > 200)) {
        return PDA_E_INVAL;
    }
    if (!s_speed) {
        s_speed = cfg_get_int("speech.speed", 100);
    }
    if (percent) {
        s_speed = percent;
        speech_set_speed(percent);
    }
    return s_speed;
}

bool pda_speech_translate(const evt_t *e, pda_event_t *out)
{
    if (!s_mine) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->type = PDA_EVT_SPEECH;
    out->key = (uint16_t)e->ctl.id;
    out->value = (int16_t)e->ctl.value;
    return true;
}

void pda_speech_words(int on)
{
    if (s_mine) {
        speech_words(on != 0);
    }
}

int pda_speech_word(int *at, int *len)
{
    uint32_t tag;
    int a, l;
    if (!s_mine || !speech_word(&tag, &a, &l)) {
        return PDA_E_NOENT;
    }
    if (at) {
        *at = a;
    }
    if (len) {
        *len = l;
    }
    return (int)(tag & 0x7fff);
}

void pda_speech_app_stopped(void)
{
    pda_speech_close();
    s_speed = 0;
}
