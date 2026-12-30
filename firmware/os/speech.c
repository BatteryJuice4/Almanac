/*
 * speech.c — text read aloud with SVOX Pico (speech.h). Untested on hardware.
 *
 * Everything lives in the app heap while a voice is open: Pico's area (both voice files and
 * its working memory, about 1 MB), the queued text and a ring of 16 kHz samples made ahead
 * of the output. speech_tick() makes sound a little at a time (a few ms a call, so the
 * screen stays quick) until the ring is full; the output's room news take it from the ring,
 * three output frames for each sample (straight lines between them), both channels alike.
 */
#include "os/speech.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/aout.h"
#include "os/cfg.h"
#include "os/lang.h"
#include "os/media.h"
#include "os/os.h"
#include "picoapi.h"
#include "picodata.h" /* picodata_mark_hook: our addition to Pico */

#define TAG "speech"

#define RATE      16000
#define RING      (RATE * 2)  /* samples made ahead: 2 s */
#define PARTS     8
#define PART_MARKS (SPEECH_PART * 4) /* a part's word marks take at most this */
#define TEXT_MAX  (PARTS * (SPEECH_PART + 48 + PART_MARKS)) /* the parts, with their marks */
#define MARKS     64 /* words made and not yet heard */
#define WORK_MEM  (1100u * 1024u) /* Pico's own working memory beside the voice: ~1.02 MB measured */
#define BUDGET_MS 8   /* longest a tick makes sound */
#define STEPS     400 /* or this many of Pico's steps (the simulator's clock may stand still) */
#define OUT_CHUNK 128 /* output frames written at a time */
#define AHEAD     (48 * 400) /* at most 400 ms queued at the output */

typedef struct {
    uint16_t at, len; /* in text[] */
    uint32_t tag;
    uint32_t start;   /* the first sample made for it (made: set once it is in Pico) */
    bool made;
} part_t;

typedef struct {
    pico_System sys;
    pico_Resource ta, sg;
    pico_Engine eng;
    char tag[8];
    size_t mark;
    void (*free_fn)(void *); /* speech_open_in's: the block is given back to it */
    /* text */
    char text[TEXT_MAX];
    part_t part[PARTS];
    int nparts;  /* queued, not yet heard; part[0] the oldest */
    int synth;   /* the part being put into Pico (index in part[]), -1: none */
    int fed;     /* its bytes put in so far */
    bool flushed; /* its end (a NUL) put in: making the rest of its sound */
    /* sound */
    int16_t ring[RING];
    uint32_t made, used; /* samples made, and taken to the output (counts since open) */
    bool out_on, draining;
    uint32_t out_base;   /* samples taken when the output started */
    uint32_t sent;       /* output frames written since it started */
    int16_t prev;        /* the last sample taken, for the lines between */
    int now;             /* the part last said to be heard (its tag), -1 none */
    uint32_t now_tag;
    int speed;
    /* words: Pico's marks as they came out (the sample they came before), the one heard */
    struct {
        uint32_t sample, tag;
        uint16_t at, len;
    } mq[MARKS];
    int mq_head, mq_n;
    bool words;     /* SPEECH_EV_WORD wanted */
    bool word_on;   /* a word is heard now */
    uint32_t word_tag;
    uint16_t word_at, word_len;
} speech_t;

static speech_t *s;

static void on_mark(const char *name);

/* ---- Voices -------------------------------------------------------------------------- */

static const struct {
    const char *tag, *sg, *name;
} k_voices[SPEECH_VOICES] = {
    {"en-US", "en-US_lh0_sg.bin", "English (US)"}, {"en-GB", "en-GB_kh0_sg.bin", "English (UK)"},
    {"de-DE", "de-DE_gl0_sg.bin", "German"},       {"es-ES", "es-ES_zl0_sg.bin", "Spanish"},
    {"fr-FR", "fr-FR_nk0_sg.bin", "French"},       {"it-IT", "it-IT_cm0_sg.bin", "Italian"},
};

static int voice_index(const char *tag)
{
    for (int i = 0; tag && i < SPEECH_VOICES; i++) {
        if (!strcmp(k_voices[i].tag, tag)) {
            return i;
        }
    }
    return -1;
}

static void voice_paths(int i, char *ta, char *sg)
{
    snprintf(ta, HAL_FS_PATH_MAX, SPEECH_DIR "/%s_ta.bin", k_voices[i].tag);
    snprintf(sg, HAL_FS_PATH_MAX, SPEECH_DIR "/%s", k_voices[i].sg);
}

/* Both files' sizes (0 if either is missing). */
static uint32_t voice_size(int i)
{
    char ta[HAL_FS_PATH_MAX], sg[HAL_FS_PATH_MAX];
    hal_fs_entry_t a, b;
    voice_paths(i, ta, sg);
    if (hal_fs_stat(ta, &a) != 0 || hal_fs_stat(sg, &b) != 0 || !a.size || !b.size) {
        return 0;
    }
    return a.size + b.size;
}

int speech_voices(const char **tags, int max)
{
    int n = 0;
    for (int i = 0; i < SPEECH_VOICES && n < max; i++) {
        if (voice_size(i)) {
            tags[n++] = k_voices[i].tag;
        }
    }
    return n;
}

const char *speech_voice_name(const char *tag)
{
    int i = voice_index(tag);
    return i < 0 ? "" : k_voices[i].name;
}

const char *speech_voice_for_user(void)
{
    const char *have[SPEECH_VOICES];
    int nh = speech_voices(have, SPEECH_VOICES);
    if (!nh) {
        return NULL;
    }
    char user[LANG_MAX][LANG_TAG_MAX + 1];
    int nu = lang_user(user);
    for (int u = 0; u < nu; u++) {
        size_t ul = strcspn(user[u], "-");
        for (int pass = 0; pass < 2; pass++) { /* the region too ("en-GB"), then the language */
            for (int h = 0; h < nh; h++) {
                bool same = pass == 0 ? !strcasecmp(user[u], have[h])
                                      : !strncasecmp(user[u], have[h], ul) && have[h][ul] == '-';
                if (same) {
                    return have[h];
                }
            }
        }
    }
    return have[0]; /* none of the user's: the first there (US English first) */
}

const char *speech_err_text(int err)
{
    switch (err) {
    case SPEECH_NO_VOICE:
        return "No voice is on the SD card. Copy one to PDA/voices.";
    case SPEECH_NO_MEMORY:
        return "Not enough memory to read aloud.";
    case SPEECH_BAD_VOICE:
        return "Couldn't load the voice.";
    case SPEECH_NO_OUTPUT:
        return "Connect headphones or a speaker to listen.";
    default:
        return "";
    }
}

/* ---- Opening and closing ------------------------------------------------------------- */

static void out_stop(void)
{
    if (s && s->out_on) {
        s->out_on = false;
        s->draining = false;
        aout_stop();
    }
}

void speech_pal_close_all(void); /* speech_pal.c */

void speech_close(void)
{
    if (!s) {
        return;
    }
    out_stop();
    picodata_mark_hook = NULL;
    if (s->sys) {
        pico_terminate(&s->sys); /* engine, resources and all */
    }
    speech_pal_close_all(); /* but not the files it left open (speech_pal.c) */
    size_t mark = s->mark;
    void (*free_fn)(void *) = s->free_fn;
    void *block = s;
    s = NULL;
    if (free_fn) {
        free_fn(block);
    } else {
        os_app_heap_release(mark);
    }
    LOG_I(TAG, "closed");
}

bool speech_is_open(void)
{
    return s != NULL;
}

int speech_open(const char *tag)
{
    return speech_open_in(tag, NULL, NULL);
}

int speech_open_in(const char *tag, void *(*alloc_fn)(size_t), void (*free_fn)(void *))
{
    speech_close();
    int v = voice_index(tag);
    uint32_t vsize = v < 0 ? 0 : voice_size(v);
    if (!vsize) {
        return SPEECH_NO_VOICE;
    }
    size_t mark = os_app_heap_mark();
    size_t mem_size = vsize + WORK_MEM;
    if (!alloc_fn && os_app_heap_free() < sizeof(speech_t) + mem_size + 16) {
        LOG_W(TAG, "%s needs %lu KB, %lu KB free", tag,
              (unsigned long)((sizeof(speech_t) + mem_size) / 1024),
              (unsigned long)(os_app_heap_free() / 1024));
        return SPEECH_NO_MEMORY;
    }
    speech_t *st;
    void *mem;
    if (alloc_fn) { /* one block from the app's allocator (a card app's pda_malloc) */
        size_t head = (sizeof(speech_t) + 15u) & ~(size_t)15u;
        uint8_t *b = alloc_fn(head + mem_size);
        st = (speech_t *)(void *)b;
        mem = b ? b + head : NULL;
        if (st) {
            memset(st, 0, sizeof(*st));
        }
    } else {
        st = os_app_alloc(sizeof(*st));
        mem = st ? os_app_alloc_raw(mem_size) : NULL;
    }
    if (!mem) {
        if (!alloc_fn) {
            os_app_heap_release(mark);
        }
        LOG_W(TAG, "%s needs %lu KB", tag, (unsigned long)((sizeof(*st) + mem_size) / 1024));
        return SPEECH_NO_MEMORY;
    }
    s = st;
    s->mark = mark;
    s->free_fn = alloc_fn ? free_fn : NULL;
    s->synth = -1;
    s->now = -1;
    s->speed = cfg_get_int("speech.speed", 100);
    snprintf(s->tag, sizeof(s->tag), "%s", tag);
    char ta[HAL_FS_PATH_MAX], sg[HAL_FS_PATH_MAX];
    char ta_name[PICO_RETSTRINGSIZE], sg_name[PICO_RETSTRINGSIZE]; /* Pico writes up to this */
    voice_paths(v, ta, sg);
    uint64_t t0 = hal_time_ms();
    bool ok = pico_initialize(mem, (pico_Uint32)mem_size, &s->sys) == PICO_OK &&
              pico_loadResource(s->sys, (const pico_Char *)ta, &s->ta) == PICO_OK &&
              pico_loadResource(s->sys, (const pico_Char *)sg, &s->sg) == PICO_OK &&
              pico_getResourceName(s->sys, s->ta, ta_name) == PICO_OK &&
              pico_getResourceName(s->sys, s->sg, sg_name) == PICO_OK &&
              pico_createVoiceDefinition(s->sys, (const pico_Char *)"V") == PICO_OK &&
              pico_addResourceToVoiceDefinition(s->sys, (const pico_Char *)"V", (pico_Char *)ta_name) == PICO_OK &&
              pico_addResourceToVoiceDefinition(s->sys, (const pico_Char *)"V", (pico_Char *)sg_name) == PICO_OK &&
              pico_newEngine(s->sys, (const pico_Char *)"V", &s->eng) == PICO_OK;
    if (!ok) {
        LOG_W(TAG, "Pico refused %s", tag);
        speech_close();
        return SPEECH_BAD_VOICE;
    }
    picodata_mark_hook = on_mark;
    LOG_I(TAG, "%s open in %lu ms (%lu KB)", tag, (unsigned long)(hal_time_ms() - t0),
          (unsigned long)(mem_size / 1024));
    return SPEECH_OK;
}

/* ---- Text in --------------------------------------------------------------------------- */

void speech_set_speed(int pct)
{
    pct = pct < 50 ? 50 : pct > 200 ? 200 : pct;
    if (s) {
        s->speed = pct;
    }
}

int speech_queued(void)
{
    return s ? s->nparts : 0;
}

bool speech_busy(void)
{
    return s && (s->nparts > 0 || s->out_on);
}

/* Room at the end of text[] for n bytes, moving the queued parts down first if needed. */
static int text_room(int n)
{
    int end = s->nparts ? s->part[s->nparts - 1].at + s->part[s->nparts - 1].len : 0;
    if (end + n <= TEXT_MAX) {
        return end;
    }
    int from = s->part[0].at;
    memmove(s->text, s->text + from, (size_t)(end - from));
    for (int i = 0; i < s->nparts; i++) {
        s->part[i].at = (uint16_t)(s->part[i].at - from);
    }
    end -= from;
    return end + n <= TEXT_MAX ? end : -1;
}

/* Is c (a byte, or the start of a UTF-8 quote or mark) punctuation around a word? n: its bytes. */
static int punct_at(const char *t, int left)
{
    unsigned char c = (unsigned char)t[0];
    if (c < 0x80) {
        return strchr(".,;:!?\"'()[]{}*_-", c) && c ? 1 : 0;
    }
    if (left >= 2 && c == 0xC2) { /* « » ¿ ¡ */
        unsigned char d = (unsigned char)t[1];
        return d == 0xAB || d == 0xBB || d == 0xBF || d == 0xA1 ? 2 : 0;
    }
    if (left >= 3 && c == 0xE2 && (unsigned char)t[1] == 0x80) { /* ‘ ’ “ ” … – — */
        unsigned char d = (unsigned char)t[2];
        return (d >= 0x98 && d <= 0x9D) || d == 0xA6 || d == 0x93 || d == 0x94 ? 3 : 0;
    }
    return 0;
}

/* The next word of text[0..len) from *i: its start and length without the punctuation
 * around it; *i moves past it. False at the end. A token of punctuation only is skipped. */
static bool next_word(const char *text, int len, int *i, int *tok, int *at, int *wl)
{
    for (;;) {
        while (*i < len && (unsigned char)text[*i] <= ' ') {
            (*i)++;
        }
        if (*i >= len) {
            return false;
        }
        int a = *i, b = *i;
        while (b < len && (unsigned char)text[b] > ' ') {
            b++;
        }
        *i = b;
        *tok = a;
        int k;
        while (a < b && (k = punct_at(text + a, b - a)) > 0) {
            a += k;
        }
        for (bool trimmed = true; trimmed && b > a;) {
            trimmed = false;
            for (int back = 1; back <= 3 && back <= b - a; back++) {
                if (punct_at(text + b - back, back) == back) {
                    b -= back;
                    trimmed = true;
                    break;
                }
            }
        }
        if (b > a) {
            *at = a;
            *wl = b - a;
            return true;
        }
    }
}

/* Pico's mark before a word: its place and length in the app's part. */
static int mark_text(char *out, int cap, int at, int wl)
{
    return snprintf(out, (size_t)cap, "<mark name='%d.%d'/>", at, wl);
}

bool speech_say(const char *text, int len, uint32_t tag)
{
    if (!s || s->nparts >= PARTS) {
        return false;
    }
    if (len > SPEECH_PART) {
        len = SPEECH_PART;
        while (len > 0 && ((unsigned char)text[len] & 0xC0) == 0x80) {
            len--; /* not inside a character */
        }
    }
    char head[32], mk[24];
    int hn = snprintf(head, sizeof(head), "<speed level='%d'>", s->speed);
    static const char tail[] = "</speed>";
    /* a mark before each word (as many as fit), so the word heard can be told */
    int marks = 0;
    for (int i = 0, tok, at, wl; next_word(text, len, &i, &tok, &at, &wl);) {
        int m = mark_text(mk, sizeof(mk), at, wl);
        if (marks + m > PART_MARKS) {
            break;
        }
        marks += m;
    }
    int total = hn + len + marks + (int)sizeof(tail) - 1;
    int at0 = text_room(total);
    if (at0 < 0) {
        return false;
    }
    char *d = s->text + at0;
    int o = 0;
    memcpy(d, head, (size_t)hn);
    o = hn;
    int from = 0, used = 0;
    for (int i = 0, tok, at, wl; next_word(text, len, &i, &tok, &at, &wl);) {
        int m = mark_text(mk, sizeof(mk), at, wl);
        if (used + m > marks) {
            break;
        }
        for (; from < tok; from++) {
            char c = text[from];
            d[o++] = c == '<' || c == '>' || c == '\0' ? ' ' : c; /* not Pico's marks */
        }
        memcpy(d + o, mk, (size_t)m);
        o += m;
        used += m;
    }
    for (; from < len; from++) {
        char c = text[from];
        d[o++] = c == '<' || c == '>' || c == '\0' ? ' ' : c;
    }
    memcpy(d + o, tail, sizeof(tail) - 1);
    o += (int)sizeof(tail) - 1;
    part_t *p = &s->part[s->nparts++];
    memset(p, 0, sizeof(*p));
    p->at = (uint16_t)at0;
    p->len = (uint16_t)o;
    p->tag = tag;
    if (s->synth < 0) {
        s->synth = s->nparts - 1;
        s->fed = 0;
        s->flushed = false;
    }
    return true;
}

void speech_words(bool on)
{
    if (s) {
        s->words = on;
    }
}

bool speech_word(uint32_t *tag, int *at, int *len)
{
    if (!s || !s->word_on) {
        return false;
    }
    if (tag) {
        *tag = s->word_tag;
    }
    if (at) {
        *at = s->word_at;
    }
    if (len) {
        *len = s->word_len;
    }
    return true;
}

void speech_stop(void)
{
    if (!s) {
        return;
    }
    out_stop();
    pico_resetEngine(s->eng, PICO_RESET_SOFT);
    s->nparts = 0;
    s->synth = -1;
    s->used = s->made; /* the ring's sound is dropped */
    s->now = -1;
    s->mq_n = 0;
    s->word_on = false;
}

/* ---- Making sound ----------------------------------------------------------------------- */

static int ring_free(void)
{
    return RING - (int)(s->made - s->used);
}

/* Pico's hook: a word's mark came out, before the samples made next. */
static void on_mark(const char *name)
{
    if (!s || s->synth < 0 || s->mq_n >= MARKS) {
        return;
    }
    int at = 0, len = 0;
    if (sscanf(name, "%d.%d", &at, &len) != 2) {
        return;
    }
    int k = (s->mq_head + s->mq_n++) % MARKS;
    s->mq[k].sample = s->made;
    s->mq[k].tag = s->part[s->synth].tag;
    s->mq[k].at = (uint16_t)at;
    s->mq[k].len = (uint16_t)len;
}

/* Some of Pico's steps; false when there is nothing to make or no room for it. */
static bool synthesize(void)
{
    if (s->synth < 0 || ring_free() < 256) {
        return false;
    }
    part_t *p = &s->part[s->synth];
    if (!p->made) {
        p->made = true;
        p->start = s->made;
    }
    if (s->fed < p->len) {
        pico_Int16 took = 0;
        if (pico_putTextUtf8(s->eng, (const pico_Char *)s->text + p->at + s->fed,
                             (pico_Int16)(p->len - s->fed), &took) != PICO_OK) {
            took = (pico_Int16)(p->len - s->fed); /* skip it */
        }
        s->fed += took;
    }
    if (s->fed >= p->len && !s->flushed) {
        pico_Int16 took = 0;
        const pico_Char end = 0; /* a NUL: say all of it now */
        pico_putTextUtf8(s->eng, &end, 1, &took);
        s->flushed = took == 1;
    }
    int16_t buf[128];
    pico_Int16 got = 0, type = 0;
    int st = pico_getData(s->eng, buf, sizeof(buf), &got, &type);
    for (int i = 0; i < got / 2; i++) {
        s->ring[s->made++ % RING] = buf[i];
    }
    if (st != PICO_STEP_BUSY) {
        if (st != PICO_STEP_IDLE) {
            LOG_W(TAG, "Pico error %d", st);
            pico_resetEngine(s->eng, PICO_RESET_FULL);
        }
        if (s->flushed || st != PICO_STEP_IDLE) { /* the part is all made */
            int next = s->synth + 1;
            s->synth = next < s->nparts ? next : -1;
            s->fed = 0;
            s->flushed = false;
        }
    }
    return true;
}

static void post(int ev, uint32_t value)
{
    evt_post_ctl(EVT_SPEECH, (unsigned)ev, (int)value);
}

/* Output frames heard so far, in samples made. */
static uint32_t heard(void)
{
    return s->out_base + aout_played() / 3;
}

/* Which part is heard now: says so when it changes, drops the parts heard. */
static void follow(void)
{
    if (!s->out_on) {
        return;
    }
    uint32_t h = heard();
    while (s->nparts > 1 && s->part[1].made && s->part[1].start <= h) {
        memmove(&s->part[0], &s->part[1], sizeof(part_t) * (size_t)(s->nparts - 1));
        s->nparts--;
        if (s->synth > 0) {
            s->synth--;
        }
        s->now = -1;
    }
    if (s->nparts && s->part[0].made && s->part[0].start <= h && s->now < 0) {
        s->now = 0;
        post(SPEECH_EV_NOW, s->part[0].tag);
    }
    /* the word heard now */
    bool moved = false;
    while (s->mq_n && s->mq[s->mq_head].sample <= h) {
        s->word_tag = s->mq[s->mq_head].tag;
        s->word_at = s->mq[s->mq_head].at;
        s->word_len = s->mq[s->mq_head].len;
        s->word_on = moved = true;
        s->mq_head = (s->mq_head + 1) % MARKS;
        s->mq_n--;
    }
    if (moved && s->words) {
        post(SPEECH_EV_WORD, s->word_tag);
    }
}

static void pump(void)
{
    if (!s) {
        return;
    }
    if (!s->out_on && s->made > s->used) {
        media_other_sound(); /* music pauses */
        if (!aout_start()) {
            LOG_W(TAG, "no output");
            speech_stop();
            post(SPEECH_EV_STOPPED, 0);
            return;
        }
        aout_volume(cfg_get_int("voice.volume", 70));
        s->out_on = true;
        s->draining = false;
        s->out_base = s->used;
        s->sent = 0;
        s->prev = s->ring[s->used % RING];
    }
    if (!s->out_on) {
        return;
    }
    int16_t lr[OUT_CHUNK * 2];
    for (;;) {
        int room = aout_room();
        if (room < OUT_CHUNK || s->sent - aout_played() >= AHEAD || s->made - s->used < OUT_CHUNK / 3) {
            break;
        }
        int n = 0;
        while (n + 3 <= OUT_CHUNK && s->used < s->made) {
            int16_t cur = s->ring[s->used++ % RING];
            for (int k = 1; k <= 3; k++) {
                int16_t v = (int16_t)(s->prev + (cur - s->prev) * k / 3);
                lr[n * 2] = lr[n * 2 + 1] = v;
                n++;
            }
            s->prev = cur;
        }
        s->sent += (uint32_t)aout_write(lr, n);
    }
    follow();
    /* everything said: let the output go once the last of it is heard */
    if (s->synth < 0 && s->used >= s->made && heard() >= s->made) {
        out_stop();
        s->nparts = 0;
        s->now = -1;
        s->word_on = false;
        post(SPEECH_EV_DONE, 0);
    }
}

void speech_tick(void)
{
    if (!s || (s->synth < 0 && !s->out_on && s->made == s->used)) {
        return;
    }
    uint64_t t0 = hal_time_ms();
    for (int i = 0; i < STEPS && hal_time_ms() - t0 < BUDGET_MS && synthesize(); i++) {
    }
    pump();
}

int32_t speech_wait_ms(void)
{
    if (!s) {
        return -1;
    }
    if (s->synth >= 0 && ring_free() >= 256) {
        return 0; /* more to make, and room for it */
    }
    return s->out_on || s->made > s->used ? 20 : -1; /* the parts heard, the end */
}

void speech_output_room(void)
{
    pump();
}

void speech_output_moved(void)
{
    if (s && s->out_on) {
        speech_stop();
        post(SPEECH_EV_STOPPED, 0);
    }
}
