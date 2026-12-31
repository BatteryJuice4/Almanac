/*
 * speech_ja.c — Japanese read aloud with Open JTalk and hts_engine (speech_ja.h).
 * Untested on hardware.
 *
 * Open JTalk's own program (bin/open_jtalk.c) does, for a sentence: text2mecab, MeCab, mecab2njd,
 * the njd_set_* steps, njd2jpcommon, JPCommon_make_label, then hts_engine's three steps (state
 * sequence, parameters, waveform). Here: the same, with jmorph.c in MeCab's place, a step at a
 * time, and hts_engine's waveform made a frame at a time by its vocoder (HTS_hidden.h) straight
 * from the parameters, rather than all at once into a buffer of the whole sentence as
 * HTS_GStreamSet_create does.
 */
#include "os/speech_ja.h"

#include <setjmp.h>
#include <string.h>

#include "hal.h"
#include "os/amalloc.h"
#include "os/jmorph.h"
#include "os/speech.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef PDA_HTS_FLOAT /* as hts_engine is built (os/speech_ja_alloc.h) */
#define double float
#include "HTS_hidden.h"
#undef double
typedef float hts_real;
#else
#include "HTS_hidden.h"
typedef double hts_real;
#endif
#include "jpcommon.h"
#include "njd.h" /* before mecab2njd.h, which uses it */
#include "mecab2njd.h"
#include "njd2jpcommon.h"
#include "njd_set_accent_phrase.h"
#include "njd_set_accent_type.h"
#include "njd_set_digit.h"
#include "njd_set_long_vowel.h"
#include "njd_set_pronunciation.h"
#include "njd_set_unvoiced_vowel.h"
#include "text2mecab.h"

#define TAG "speech_ja"

/* The voice and a run's work, measured with sja_peak (tests/unit/test_speech_ja.c): 1.45 MB
 * and up to 1.34 MB in float, 2.4 MB in double (the simulator) */
#ifdef PDA_HTS_FLOAT
#define HEAP (3u * 1024u * 1024u)
#else
#define HEAP (4u * 1024u * 1024u + 512u * 1024u)
#endif
#define TEXT_MAX      600
#define PIECE_MAX     (JM_TEXT_MAX - 16) /* a piece's bytes once text2mecab widens ASCII (x3) */
#define FPERIOD       (SJA_RATE / 200)   /* 5 ms frames */
#define BREATH        20  /* morae said without a pause, at most, where a particle allows */
#define LONG_FRAMES   30  /* frames a sound takes on average, past which they are nonsense... */
#define NORMAL_FRAMES 17  /* ... and brought back to this (measured: 17 in ordinary speech) */
#define PARAM_DIMS    4   /* parameter dimensions solved a step (67 in all: ~0.3 ms each on a PC) */
#define RUN_FRAMES    700 /* and at most this many frames (3.5 s, ~1 MB of work in float) */
#define RUN_LABELS    28  /* sounds (labels) made into parameters at once: ~2 s */
#define ALPHA         0.42 /* the frequency warping for 16 kHz (the voice's 48 kHz: 0.55) */
#define ALIGN8(n)     (((n) + 7u) & ~(size_t)7u)

enum { IDLE, CUT, WORDS, SOUNDS, PARAMS, FRAMES };

typedef struct {
    jm_t *jm;
    amalloc_t heap;
    sja_mem_t region[SJA_REGIONS]; /* what is left of each for the heap */
    int nregions;
    HTS_Engine engine;
    NJD njd;
    JPCommon jpc;
    bool engine_on, njd_on;
    bool broken; /* ran out of memory inside the libraries: only closing is left */
    /* the part */
    char text[TEXT_MAX + 1];
    int len, at;
    void (*piece_fn)(int at, int len);
    int piece_at, piece_len;
    int phase;
    int speed;
    /* the sound of a piece */
    HTS_Vocoder voc;
    bool voc_on;
    int lab_from, lab_n, runs; /* the labels still to say; runs made beyond the first */
    size_t p_stream, p_dim;    /* PARAMS: the next stream and dimension to solve */
    size_t frames, frame, msd_frame;
    hts_real raw[FPERIOD];
    int16_t fbuf[FPERIOD];
    int fb_at, fb_n;
} sja_t;

static sja_t *s;

/* Out of memory: neither library checks what malloc gives (hts_engine stopped the program),
 * so inside guard() a failed allocation jumps back out of them, and the voice is broken: its
 * memory, all of it the caller's, is let go with it (speech.c closes it). */
static jmp_buf s_oom;
static bool s_guard;
static size_t s_limit; /* sja_limit's: the most of the heap to use (0: all) */

#define GUARD(ok_expr, failed)                                                                     \
    do {                                                                                           \
        if (setjmp(s_oom)) {                                                                       \
            s_guard = false;                                                                       \
            LOG_W(TAG, "out of memory");                                                           \
            failed;                                                                                \
        } else {                                                                                   \
            s_guard = true;                                                                        \
            ok_expr;                                                                               \
            s_guard = false;                                                                       \
        }                                                                                          \
    } while (0)

/* ---- Memory (speech_ja_alloc.h) ----------------------------------------------------------- */

/* amalloc's chunks: from the regions in turn, the smallest that holds it. */
static void *heap_grow(size_t size)
{
    int best = -1;
    size = ALIGN8(size);
    for (int i = 0; s && i < s->nregions; i++) {
        if (s->region[i].size >= size && (best < 0 || s->region[i].size < s->region[best].size)) {
            best = i;
        }
    }
    if (best < 0) {
        return NULL;
    }
    void *p = s->region[best].at;
    s->region[best].at = (uint8_t *)p + size;
    s->region[best].size -= size;
    return p;
}

static void out_of_memory(size_t n)
{
    LOG_W(TAG, "out of memory (%lu bytes)", (unsigned long)n);
    if (s_guard) {
        s_guard = false;
        longjmp(s_oom, 1);
    }
}

void *speech_ja_malloc(size_t n)
{
    void *p = NULL;
    if (s && (!s_limit || s->heap.in_use + n <= s_limit)) {
        p = amalloc(&s->heap, n ? n : 1);
    }
    if (!p) {
        out_of_memory(n);
    }
    return p;
}

void *speech_ja_calloc(size_t n, size_t m)
{
    size_t t = n * m;
    void *p = speech_ja_malloc(t);
    if (p) {
        memset(p, 0, t);
    }
    return p;
}

void *speech_ja_realloc(void *p, size_t n)
{
    void *q = s && (!s_limit || s->heap.in_use + n <= s_limit) ? arealloc(&s->heap, p, n) : NULL;
    if (!q && n) {
        out_of_memory(n);
    }
    return q;
}

void sja_limit(size_t bytes)
{
    s_limit = bytes;
}

void speech_ja_free(void *p)
{
    if (s && p) {
        afree(&s->heap, p);
    }
}

char *speech_ja_strdup(const char *str)
{
    size_t n = strlen(str) + 1;
    char *p = speech_ja_malloc(n);
    if (p) {
        memcpy(p, str, n);
    }
    return p;
}

size_t sja_peak(void)
{
    return s ? s->heap.peak : 0;
}

size_t sja_used(void)
{
    return s ? s->heap.in_use : 0;
}

int sja_runs(void)
{
    return s ? s->runs : 0;
}

/* hts_engine's file (HTS_misc.c, HTS_ALMANAC): read from the card a little at a time. */
int HTS_almanac_open(const char *name, size_t *size)
{
    hal_fs_entry_t e;
    if (hal_fs_stat(name, &e) != 0 || !e.size) {
        return -1;
    }
    *size = e.size;
    return hal_fs_open(name, HAL_FS_READ);
}

size_t HTS_almanac_pread(int fd, size_t at, void *buf, size_t n)
{
    if (hal_fs_seek(fd, (uint32_t)at) < 0) {
        return 0;
    }
    int got = hal_fs_read(fd, buf, (int)n);
    return got > 0 ? (size_t)got : 0;
}

void HTS_almanac_close(int fd)
{
    hal_fs_close(fd);
}

/* ---- Opening and closing ---------------------------------------------------------------- */

size_t sja_base(void)
{
    return ALIGN8(sizeof(sja_t)) + ALIGN8(jm_need());
}

size_t sja_need(void)
{
    return sja_base() + HEAP;
}

int sja_open(const sja_mem_t *mem, int n, const char *dic_path, const char *voice_path)
{
    sja_close();
    size_t total = 0;
    for (int i = 0; i < n && i < SJA_REGIONS; i++) {
        total += mem[i].size;
    }
    if (n < 1 || n > SJA_REGIONS || mem[0].size < sja_base() || total < sja_need()) {
        return SPEECH_NO_MEMORY;
    }
    uint8_t *b = mem[0].at;
    s = (sja_t *)(void *)b;
    memset(s, 0, sizeof(*s));
    void *jmem = b + ALIGN8(sizeof(sja_t));
    s->region[0].at = b + sja_base();
    s->region[0].size = mem[0].size - sja_base();
    for (int i = 1; i < n; i++) {
        s->region[i] = mem[i];
    }
    s->nregions = n;
    amalloc_reset(&s->heap, heap_grow, 64u * 1024u);
    s->speed = 100;
    int err = jm_open(&s->jm, jmem, dic_path);
    if (err != JM_OK) {
        LOG_W(TAG, "dictionary: %d", err);
        s = NULL;
        return err == JM_NO_FILE ? SPEECH_NO_VOICE : SPEECH_BAD_VOICE;
    }
    HTS_Engine_initialize(&s->engine);
    s->engine_on = true;
    char *voices[1] = {(char *)voice_path};
    bool loaded = false;
    GUARD(loaded = HTS_Engine_load(&s->engine, voices, 1) == TRUE, {
        jm_close(s->jm);
        s = NULL; /* its memory is the caller's: nothing to free */
        return SPEECH_NO_MEMORY;
    });
    if (!loaded ||
        strcmp(HTS_Engine_get_fullcontext_label_format(&s->engine), "HTS_TTS_JPN") != 0) {
        LOG_W(TAG, "the voice was refused");
        sja_close();
        return SPEECH_BAD_VOICE;
    }
    HTS_Engine_set_sampling_frequency(&s->engine, SJA_RATE);
    HTS_Engine_set_fperiod(&s->engine, FPERIOD);
    HTS_Engine_set_alpha(&s->engine, ALPHA);
    HTS_Engine_set_audio_buff_size(&s->engine, 0);
    NJD_initialize(&s->njd);
    JPCommon_initialize(&s->jpc);
    s->njd_on = true;
    s->phase = IDLE;
    LOG_I(TAG, "open: %lu KB of its memory used by the voice",
          (unsigned long)(s->heap.in_use / 1024));
    return SPEECH_OK;
}

static void end_piece(void)
{
    if (s->voc_on) {
        HTS_Vocoder_clear(&s->voc);
        s->voc_on = false;
    }
    HTS_Engine_refresh(&s->engine);
    JPCommon_refresh(&s->jpc);
    NJD_refresh(&s->njd);
    s->fb_at = s->fb_n = 0;
}

void sja_close(void)
{
    if (!s) {
        return;
    }
    if (s->broken) { /* out of memory inside the libraries: their state is let go unread */
        jm_close(s->jm);
        s = NULL;
        return;
    }
    if (s->njd_on) {
        end_piece();
        NJD_clear(&s->njd);
        JPCommon_clear(&s->jpc);
    }
    if (s->engine_on) {
        HTS_Engine_clear(&s->engine);
    }
    jm_close(s->jm);
    s = NULL;
}

/* ---- Text in ---------------------------------------------------------------------------- */

void sja_say(const char *text, int len, void (*piece)(int at, int len))
{
    if (!s) {
        return;
    }
    sja_reset();
    if (len > TEXT_MAX) {
        len = TEXT_MAX;
        while (len > 0 && ((unsigned char)text[len] & 0xC0) == 0x80) {
            len--;
        }
    }
    memcpy(s->text, text, (size_t)len);
    s->text[len] = '\0';
    s->len = len;
    s->at = 0;
    s->piece_fn = piece;
    s->phase = CUT;
}

void sja_reset(void)
{
    if (s && !s->broken && s->phase != IDLE) {
        end_piece();
        s->phase = IDLE;
    }
}

void sja_set_speed(int pct)
{
    if (s) {
        s->speed = pct < 50 ? 50 : pct > 200 ? 200 : pct;
    }
}

/* Is there a piece's end after the character at t (its bytes n)? Japanese and full-width
 * punctuation, ! ? and a line's end (not . or ,: numbers have them). */
static bool piece_end(const char *t, int n)
{
    static const char *const k_ends[] = {"。", "、", "！", "？", "．", "，",
                                         "；", "：", "!",  "?",  "\n", "…"};
    for (size_t i = 0; i < sizeof(k_ends) / sizeof(k_ends[0]); i++) {
        if ((int)strlen(k_ends[i]) == n && !memcmp(t, k_ends[i], (size_t)n)) {
            return true;
        }
    }
    return false;
}

static int char_len(unsigned char c)
{
    return c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
}

/* The next piece from s->at: [*a, *b), at most PIECE_MAX bytes; false at the end. */
static bool next_piece(int *a, int *b)
{
    while (s->at < s->len && ((unsigned char)s->text[s->at] <= ' ')) {
        s->at++;
    }
    if (s->at >= s->len) {
        return false;
    }
    int i = s->at, last_space = -1, wide = 0;
    bool full = false;
    while (i < s->len) {
        if (i > s->at && (unsigned char)s->text[i] <= ' ' && (unsigned char)s->text[i - 1] >= 0x80) {
            int j = i;
            while (j < s->len && (unsigned char)s->text[j] <= ' ') {
                j++;
            }
            if (j < s->len && (unsigned char)s->text[j] >= 0x80) {
                break; /* a space between Japanese letters (a line break made one): a phrase ends */
            }
        }
        int n = char_len((unsigned char)s->text[i]);
        int w = n == 1 ? 3 : n; /* text2mecab makes ASCII full width */
        if (wide + w > PIECE_MAX) {
            full = true;
            break;
        }
        if (s->text[i] == ' ') {
            last_space = i;
        }
        wide += w;
        i += n;
        if (piece_end(s->text + i - n, n)) {
            break;
        }
    }
    if (full && last_space > s->at) {
        i = last_space + 1; /* too long without punctuation: cut at a space if there is one */
    }
    *a = s->at;
    *b = i;
    s->at = i;
    return true;
}

/* ---- Making sound ----------------------------------------------------------------------- */

/* A label's a2 (its mora's place in its accent phrase, from 1), or 0 for a pause or silence. */
static int label_a2(const char *lab)
{
    const char *p = strstr(lab, "/A:");
    if (!p) {
        return 0;
    }
    p = strchr(p + 3, '+');
    return p && p[1] >= '0' && p[1] <= '9' ? atoi(p + 1) : 0;
}

/* Is the label a pause (its phoneme "pau")? */
static bool label_is_pause(const char *lab)
{
    const char *p = strchr(lab, '-');
    return p && !strncmp(p + 1, "pau+", 4);
}

/* Parameters for the next run of labels from lab_from: all that are left, or RUN_LABELS (about
 * 2 s of speech) cut where an accent phrase starts. A long piece is said in runs so the work of
 * one (its states and parameters, ~250 KB a second of speech in float) stays bounded; each run's
 * pitch and spectrum are smoothed on their own, and the one vocoder carries on across them.
 * False if hts_engine failed. */
static bool run(void)
{
    char **lab = JPCommon_get_label_feature(&s->jpc);
    int from = s->lab_from, n = s->lab_n - from;
    if (n > RUN_LABELS + RUN_LABELS / 3) { /* (no short run left at the end) */
        int cut = 0, pause = 0;
        for (int i = from + RUN_LABELS / 2; i <= from + RUN_LABELS; i++) {
            if (label_is_pause(lab[i])) {
                pause = i; /* best: a pause, where the seam can't be heard */
            } else if (label_a2(lab[i]) == 1 && label_a2(lab[i - 1]) != 1) {
                cut = i; /* else where an accent phrase starts */
            }
        }
        n = (pause ? pause : cut ? cut : from + RUN_LABELS) - from;
    }
    s->lab_from += n;
    HTS_Engine_refresh(&s->engine);
    HTS_Engine_set_speed(&s->engine, s->speed / 100.0);
    if (HTS_Engine_generate_state_sequence_from_strings(&s->engine, lab + from, (size_t)n) !=
        TRUE) {
        return false;
    }
    /* Sounds far too long (a breath group the voice never learned, such as a 20-digit number,
     * where no breath can go): made again faster, to normal lengths, so a run's work stays
     * within its memory whatever the text. */
    size_t frames = HTS_SStreamSet_get_total_frame(&s->engine.sss);
    if (frames > (size_t)n * LONG_FRAMES) {
        double k = (double)frames / ((double)n * NORMAL_FRAMES);
        LOG_W(TAG, "sounds too long (%lu frames for %d): %.1f times faster", (unsigned long)frames,
              n, k);
        HTS_Engine_refresh(&s->engine);
        HTS_Engine_set_speed(&s->engine, s->speed / 100.0 * k);
        if (HTS_Engine_generate_state_sequence_from_strings(&s->engine, lab + from, (size_t)n) !=
            TRUE) {
            return false;
        }
    }
    /* Still more frames than a run's memory holds: fewer sounds, cut where the frames fit */
    frames = HTS_SStreamSet_get_total_frame(&s->engine.sss);
    if (frames > RUN_FRAMES && n > 1) {
        size_t nstate = HTS_Engine_get_nstate(&s->engine), sum = 0;
        int fit = 1, cut = 0;
        for (int i = 0; i < n; i++) {
            size_t f = 0;
            for (size_t k = 0; k < nstate; k++) {
                f += HTS_Engine_get_state_duration(&s->engine, (size_t)i * nstate + k);
            }
            if (sum + f > RUN_FRAMES) {
                break;
            }
            sum += f;
            fit = i + 1;
            if (i + 1 < n && (label_is_pause(lab[from + i + 1]) ||
                              (label_a2(lab[from + i + 1]) == 1 && label_a2(lab[from + i]) != 1))) {
                cut = i + 1; /* the next run would start at a pause or an accent phrase */
            }
        }
        int m = cut >= fit / 2 && cut > 0 ? cut : fit;
        s->lab_from -= n - m; /* the rest in the next run */
        n = m;
        HTS_Engine_refresh(&s->engine); /* (its speed stays as set above) */
        if (HTS_Engine_generate_state_sequence_from_strings(&s->engine, lab + from, (size_t)n) !=
            TRUE) {
            return false;
        }
    }
    /* the parameters' set-up; PARAMS solves them a dimension at a time (params_step) */
    if (HTS_Engine_generate_parameter_sequence(&s->engine) != TRUE) {
        return false;
    }
    HTS_PStreamSet *pss = &s->engine.pss;
    if (HTS_PStreamSet_get_nstream(pss) < 2 || HTS_PStreamSet_get_vector_length(pss, 1) != 1) {
        return false;
    }
    s->p_stream = s->p_dim = 0;
    s->phase = PARAMS;
    return true;
}

/* Some of a run's parameters; true once they are all made and its frames can start. */
static bool params_step(void)
{
    for (int i = 0; i < PARAM_DIMS; i++) {
        if (HTS_PStreamSet_almanac_mlpg_step(&s->engine.pss, &s->p_stream, &s->p_dim) == TRUE) {
            return true;
        }
    }
    return false;
}

/* The run's parameters are made: its frames start. */
static void run_ready(void)
{
    HTS_PStreamSet *pss = &s->engine.pss;
    s->frames = HTS_PStreamSet_get_total_frame(pss);
    s->frame = s->msd_frame = 0;
    if (!s->voc_on) { /* one vocoder for the piece: its runs join without a seam in its filter */
        HTS_Vocoder_initialize(&s->voc, HTS_PStreamSet_get_vector_length(pss, 0) - 1,
                               s->engine.condition.stage, s->engine.condition.use_log_gain,
                               SJA_RATE, FPERIOD);
        s->voc_on = true;
    }
    s->phase = FRAMES;
}

/* A word's field k (0: its surface) into out; false if it has none. */
static bool word_field(const char *w, int k, char *out, int cap)
{
    for (; k > 0 && w; k--) {
        w = strchr(w, ',');
        w = w ? w + 1 : NULL;
    }
    if (!w) {
        return false;
    }
    int n = 0;
    while (w[n] && w[n] != ',' && n < cap - 1) {
        out[n] = w[n];
        n++;
    }
    out[n] = '\0';
    return true;
}

/* Part of speech: 0 other, 1 a particle or an auxiliary (助詞, 助動詞), 2 punctuation (記号). */
static int word_kind(const char *w)
{
    char pos[32];
    if (!w || !word_field(w, 1, pos, sizeof(pos))) {
        return 0;
    }
    return !strcmp(pos, "助詞") || !strcmp(pos, "助動詞") ? 1 : !strcmp(pos, "記号") ? 2 : 0;
}

/* A word's morae (its field "accent/morae"), at least 1 for a word that is said. */
static int word_morae(const char *w)
{
    char am[16];
    if (!word_field(w, 10, am, sizeof(am))) {
        return 1;
    }
    const char *sl = strchr(am, '/');
    return sl && sl[1] >= '0' && sl[1] <= '9' ? atoi(sl + 1) : 0;
}

/* A piece's words to its sounds and the first run's parameters: false if it says nothing or
 * failed. */
static bool sounds(void)
{
    int n = jm_words(s->jm);
    if (n <= 0) {
        return false;
    }
    char **feat = speech_ja_malloc(sizeof(char *) * (size_t)(n + n / 2 + 1));
    if (!feat) {
        return false;
    }
    /* A breath after a particle once a breath group passes BREATH morae: the voice was trained
     * on short ones, and past them its sounds' lengths go wild (Open JTalk itself makes 78 s of a
     * 15 s sentence without punctuation). */
    static const char k_pause[] = "、,記号,読点,*,*,*,*,、,、,、,*/*,*";
    int nf = 0, morae = 0;
    for (int i = 0; i < n; i++) {
        const char *w = jm_word(s->jm, i);
        feat[nf++] = (char *)w;
        int kind = word_kind(w);
        morae = kind == 2 ? 0 : morae + word_morae(w);
        if (morae >= BREATH && kind == 1 && i + 1 < n && word_kind(jm_word(s->jm, i + 1)) == 0) {
            feat[nf++] = (char *)k_pause;
            morae = 0;
        }
    }
    mecab2njd(&s->njd, feat, nf);
    speech_ja_free(feat);
    njd_set_pronunciation(&s->njd);
    njd_set_digit(&s->njd);
    njd_set_accent_phrase(&s->njd);
    njd_set_accent_type(&s->njd);
    njd_set_unvoiced_vowel(&s->njd);
    njd_set_long_vowel(&s->njd);
    njd2jpcommon(&s->jpc, &s->njd);
    JPCommon_make_label(&s->jpc);
    if (JPCommon_get_label_size(&s->jpc) <= 2) {
        return false; /* silence only */
    }
    s->lab_from = 0;
    s->lab_n = JPCommon_get_label_size(&s->jpc);
    s->runs = 0;
    if (!run()) {
        LOG_W(TAG, "hts_engine failed on a piece");
        return false;
    }
    return true;
}

/* The next frame's samples into fbuf. */
static void frame(void)
{
    HTS_PStreamSet *pss = &s->engine.pss;
    HTS_Condition *c = &s->engine.condition;
    size_t i = s->frame++;
    hts_real lf0;
    if (HTS_PStreamSet_is_msd(pss, 1)) {
        lf0 = HTS_PStreamSet_get_msd_flag(pss, 1, i)
                  ? HTS_PStreamSet_get_parameter(pss, 1, s->msd_frame++, 0)
                  : HTS_NODATA;
    } else {
        lf0 = HTS_PStreamSet_get_parameter(pss, 1, i, 0);
    }
    size_t nlpf = 0;
    hts_real *lpf = NULL;
    if (HTS_PStreamSet_get_nstream(pss) >= 3) {
        nlpf = HTS_PStreamSet_get_vector_length(pss, 2);
        lpf = HTS_PStreamSet_get_parameter_vector(pss, 2, i);
    }
    HTS_Vocoder_synthesize(&s->voc, HTS_PStreamSet_get_vector_length(pss, 0) - 1, lf0,
                           HTS_PStreamSet_get_parameter_vector(pss, 0, i), nlpf, lpf, c->alpha,
                           c->beta, c->volume, s->raw, NULL);
    for (int k = 0; k < FPERIOD; k++) {
        hts_real v = s->raw[k];
        s->fbuf[k] = (int16_t)(v > 32767.0 ? 32767 : v < -32768.0 ? -32768 : (int)v);
    }
    s->fb_at = 0;
    s->fb_n = FPERIOD;
}

int sja_step(int16_t *out, int cap, int *got)
{
    *got = 0;
    if (!s || s->broken) {
        return s ? -1 : 0;
    }
    switch (s->phase) {
    case IDLE:
        return 0;
    case CUT: {
        int a, b;
        if (!next_piece(&a, &b)) {
            s->phase = IDLE;
            return 0;
        }
        char piece[PIECE_MAX + 1], mec[JM_TEXT_MAX + 1];
        memcpy(piece, s->text + a, (size_t)(b - a));
        piece[b - a] = '\0';
        text2mecab(mec, piece);
        if (jm_begin(s->jm, mec, (int)strlen(mec)) == JM_OK) {
            s->piece_at = a;
            s->piece_len = b - a;
            s->phase = WORDS;
        }
        return 1;
    }
    case WORDS: {
        int r = jm_step(s->jm);
        if (r < 0) {
            LOG_W(TAG, "words: %d", r);
            s->phase = CUT; /* skip the piece */
        } else if (r == 0) {
            s->phase = SOUNDS;
        }
        return 1;
    }
    case SOUNDS: {
        bool ok = false;
        GUARD(ok = sounds(), {
            s->broken = true;
            s->phase = IDLE;
            return -1;
        });
        if (!ok) {
            end_piece();
            s->phase = CUT;
        }
        return 1;
    }
    case PARAMS: {
        bool done = false;
        GUARD(done = params_step(), {
            s->broken = true;
            s->phase = IDLE;
            return -1;
        });
        if (done) {
            run_ready();
            if (s->runs == 0 && s->piece_fn) { /* the piece's sound starts now */
                s->piece_fn(s->piece_at, s->piece_len);
            }
        }
        return 1;
    }
    case FRAMES:
        while (*got < cap) {
            if (s->fb_at >= s->fb_n) {
                if (s->frame >= s->frames) {
                    if (s->lab_from < s->lab_n) {
                        s->runs++;
                        bool ok = false;
                        GUARD(ok = run(), {
                            s->broken = true;
                            s->phase = IDLE;
                            return -1;
                        });
                        if (!ok) {
                            LOG_W(TAG, "hts_engine failed on a run");
                            end_piece();
                            s->phase = CUT;
                        }
                        return 1; /* the next run's parameters were this step's work */
                    }
                    end_piece();
                    s->phase = CUT;
                    return 1;
                }
                frame();
            }
            int take = s->fb_n - s->fb_at;
            if (take > cap - *got) {
                take = cap - *got;
            }
            memcpy(out + *got, s->fbuf + s->fb_at, sizeof(int16_t) * (size_t)take);
            s->fb_at += take;
            *got += take;
        }
        return 1;
    default:
        return 0;
    }
}
