/*
 * readtext — Read Aloud for text held in memory (os/readtext.h). Parts are queued a few at a
 * time (each tagged with its place in the text), so a word's place is the part's tag plus its
 * place in the part.
 */
#include "os/readtext.h"

#include <string.h>

#include "os/cfg.h"
#include "os/speech.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

static struct {
    const char *text;
    int n, next; /* the text, and where the next part starts */
    bool on;
    char part[SPEECH_PART + 4];
} s_rt;

int readtext_part_end(const char *buf, int n, bool last)
{
    if (last && n <= SPEECH_PART) {
        return n;
    }
    int lim = n < SPEECH_PART ? n : SPEECH_PART, cut = -1, space = -1;
    for (int i = 0; i < lim; i++) {
        char c = buf[i], next = i + 1 < n ? buf[i + 1] : ' ';
        if (c == '\n') {
            if (i >= 40 || (i + 1 < n && buf[i + 1] == '\n')) {
                return i + 1; /* a line break: a heading or a paragraph's end */
            }
            space = i + 1;
        } else if ((c == '.' || c == '!' || c == '?' || c == ';') && (next == ' ' || next == '\n' ||
                                                                       next == '"' || next == '\'')) {
            cut = i + 1;
            if (cut >= 60) {
                return cut; /* a sentence of a good length */
            }
        } else if (c == ' ') {
            space = i + 1;
        }
    }
    if (cut > 0) {
        return cut;
    }
    if (space > 0) {
        return space;
    }
    while (lim > 0 && ((unsigned char)buf[lim] & 0xC0) == 0x80) {
        lim--; /* not inside a character */
    }
    return lim > 0 ? lim : n;
}

bool readtext_part_words(char *t, int n)
{
    bool any = false;
    for (int i = 0; i < n; i++) {
        char c = t[i];
        if (c == '*' || c == '_' || c == '#' || c == '\\' || c == '\r' || c == '\n' || c == '\t' ||
            c == '>' || c == '`' || c == '[' || c == ']') {
            t[i] = ' ';
        } else if ((unsigned char)c > ' ') {
            any = true;
        }
    }
    return any;
}

const char *readtext_voice(void)
{
    const char *have[SPEECH_VOICES];
    int n = speech_voices(have, SPEECH_VOICES);
    const char *chosen = cfg_get_str("reader.voice", "");
    for (int i = 0; i < n; i++) {
        if (!strcmp(have[i], chosen)) {
            return have[i];
        }
    }
    return speech_voice_for_user();
}

/* "Loading voice..." while the voice is read from the card (the app draws its screen again). */
static void busy(void)
{
    ui_rect_t r = ui_anchor_rect(ui_rect(30, 100, 180, 36), UI_A_WIDE | UI_A_VCENTER);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_draw_round_rect(r, 3, ui_role(UI_ROLE_FRAME));
    ui_draw_text_centered(&ui_font_bold, r, tr("Loading voice..."), ui_role(UI_ROLE_TEXT));
    ui_fb_flush();
}

/* Queues parts until the voice has a few to go on with. */
static void more(void)
{
    while (s_rt.on && speech_queued() < 3 && s_rt.next < s_rt.n) {
        int left = s_rt.n - s_rt.next, take = left < SPEECH_PART + 4 ? left : SPEECH_PART + 4;
        memcpy(s_rt.part, s_rt.text + s_rt.next, (size_t)take);
        int len = readtext_part_end(s_rt.part, take, take == left);
        if (readtext_part_words(s_rt.part, len) &&
            !speech_say(s_rt.part, len, (uint32_t)s_rt.next)) {
            break; /* full after all: when a part has been heard */
        }
        s_rt.next += len;
    }
}

bool readtext_start(const char *text, int n, int from)
{
    readtext_stop();
    const char *voice = readtext_voice();
    int err = voice ? SPEECH_OK : SPEECH_NO_VOICE;
    if (voice) {
        busy();
        err = speech_open(voice);
    }
    if (err != SPEECH_OK) {
        ui_alert(UI_ALERT_ERROR, "Read Aloud", speech_err_text(err), "OK");
        return false;
    }
    speech_set_speed(cfg_get_int("speech.speed", 100));
    speech_words(true);
    s_rt.text = text;
    s_rt.n = n;
    s_rt.next = from < 0 ? 0 : from > n ? n : from;
    s_rt.on = true;
    more();
    if (!speech_busy()) {
        readtext_stop(); /* nothing to say */
    }
    return true;
}

void readtext_stop(void)
{
    if (s_rt.on) {
        s_rt.on = false;
        speech_stop();
        speech_close();
    }
}

bool readtext_on(void)
{
    return s_rt.on;
}

int readtext_event(const evt_t *e, int *at, int *len)
{
    if (!s_rt.on || e->type != EVT_SPEECH) {
        return READTEXT_NONE;
    }
    if (e->ctl.id == SPEECH_EV_WORD) {
        uint32_t tag;
        int a, l;
        if (speech_word(&tag, &a, &l)) {
            *at = (int)tag + a;
            *len = l;
        } else {
            *at = *len = 0;
        }
        return READTEXT_WORD;
    }
    if (e->ctl.id == SPEECH_EV_NOW || e->ctl.id == SPEECH_EV_DONE) {
        more();
        if (e->ctl.id == SPEECH_EV_NOW || speech_busy()) {
            return READTEXT_NONE;
        }
    }
    readtext_stop(); /* the end, or the sound went elsewhere */
    *at = *len = 0;
    return READTEXT_END;
}
