/*
 * speech.c — text read aloud with SVOX Pico (speech.h). Untested on hardware.
 *
 * Everything lives in the app heap while a voice is open: Pico's area (both voice files and
 * its working memory, about 1 MB), the queued text and a ring of 16 kHz samples made ahead
 * of the output. speech_tick() makes sound a little at a time (a few ms a call, so the
 * screen stays quick) until the ring is full; the output's room news take it from the ring,
 * three output frames for each sample (straight lines between them), both channels alike.
 *
 * On a device with two cores (2026-12-31) the sound is made by a worker on the other one
 * (hal_worker_start: core 1 on the RP2350), so the screen never waits for it, however long a
 * step: the OS's loop only queues text, takes sound from the ring to the output and follows
 * the words heard. Two locks: s_eng (held by the worker for each step, and by the loop to
 * reset or close the engine) before s_mx (what both share: the parts, the text, the ring's
 * count and the word marks; held only for a moment). The engines are called without s_mx. With
 * no worker (the simulator's scripts, the tests) all of it runs in the loop as before.
 *
 * Japanese (2026-12-31) is made by os/speech_ja.c (Open JTalk and hts_engine), also at 16 kHz:
 * the same queue, ring and output; its memory comes in up to three regions (open_ja), and a
 * part's words are told a piece (a clause) at a time rather than word by word.
 */
#include "os/speech.h"
#include "os/speech_ja.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/aout.h"
#include "os/cfg.h"
#include "os/lang.h"
#include "os/media.h"
#include "os/dbindex.h"
#include "os/os.h"
#include "lua/lua_rt.h"
#include "picoapi.h"
#include "picodata.h" /* picodata_mark_hook: our addition to Pico */

#define TAG "speech"

#define RATE      16000
#define RING      (RATE * 2)  /* samples made ahead: 2 s */
#define PARTS     8
#define PART_MARKS (SPEECH_PART * 4) /* a part's word marks take at most this */
#define TEXT_MAX  (PARTS * (SPEECH_PART + 48 + PART_MARKS)) /* the parts, with their marks */
#define MARKS     64 /* words made and not yet heard */
/* Pico's memory comes in four blocks (2026-12-30): its own pool (POOL), the voice's two files
 * and its engine's working memory (ENGINE: picoctrl.h's PICOCTRL_DEFAULT_ENGINE_SIZE), the last
 * three through picopal_mpr_alloc (speech_pal.c), Pico's memory protection hook, so they need
 * not lie together. When the app heap cannot hold them all (the 8 MB board: 1.5 MB heap, a
 * voice 1.8 to 2.4 MB) the biggest go into memory nobody uses while it reads: the Lua arena
 * when no Lua app runs (lua_rt_lend) and Date Book and Address's index cache (dbx_lend). */
#define POOL      (48u * 1024u)  /* ~19 KB measured on a PC (64-bit pointers) */
#define ENGINE    1000000u
#define SLACK     64u            /* each block's room beyond its size (Pico aligns) */
#define SMALL     (4u * 1024u)   /* Pico's small protected allocations (one of 100 bytes) */
#define BUDGET_MS 8   /* longest a tick makes sound */
#define STEPS     400 /* or this many of Pico's steps (the simulator's clock may stand still) */
#define OUT_CHUNK 128 /* output frames written at a time */
#define AHEAD     (48 * 400)                      /* at most 400 ms queued at the output */
#define WORK_TEXT (SPEECH_PART + 48 + PART_MARKS) /* a part's text, copied for the engine */
/* the worker's stack (SRAM, port/rp2350/FreeRTOSConfig.h): at most 16 KB used for Japanese (Open
 * JTalk keeps 1 KB buffers on it), 8.4 KB for Pico, measured in the simulator's 64-bit build */
#define WORK_STACK (20u * 1024u)

typedef struct {
    uint16_t at, len; /* in text[] */
    uint32_t tag;
    uint32_t start;   /* the first sample made for it (made: set once it is in Pico) */
    bool made;
} part_t;

typedef struct {
    bool ja;        /* Japanese: os/speech_ja.c, not Pico */
    bool ja_broken; /* ... which ran out of memory: closed at the end of the tick */
    pico_System sys;
    pico_Resource ta, sg;
    pico_Engine eng;
    char tag[8];
    size_t mark;
    void (*free_fn)(void *); /* speech_open_in's: the block is given back to it */
    void *block;             /* the app's block (NULL: all in lent memory) */
    void (*listen)(int ev, uint32_t value); /* speech_open_aside's: news goes here, not to the app */
    bool borrowed;    /* listen is the screen reader's for a moment, in an app's voice */
    bool saved_words; /* ... and the app's word_on, given back with it */
    bool lent_lua, lent_idx; /* memory borrowed for the blocks below */
    uint8_t *blk[3];         /* the text analysis, the sound, the engine (picopal_mpr_alloc's) */
    uint8_t *small;          /* SMALL bytes for the rest it asks for */
    size_t small_used;
    size_t blk_size[3];
    bool blk_used[3];
    /* text */
    char text[TEXT_MAX];
    char work[WORK_TEXT]; /* the worker's copy of what it gives the engine (text[] may move) */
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
static hal_worker_t *s_worker;  /* NULL: the sound is made in the OS's loop */
static hal_mutex_t s_eng, s_mx; /* (NULL without a worker: no locking) */
static bool s_live;             /* s is open for the worker (under s_eng) */
static bool s_tried;            /* the worker was asked for */

#define LOCK()   hal_mutex_lock(s_mx)
#define UNLOCK() hal_mutex_unlock(s_mx)

static void on_mark(const char *name);
static void stop_sound(void);
static void give_back(void);
static bool s_aside_saying; /* speech_aside_say is queuing: not an app's speech_say */

/* ---- Voices -------------------------------------------------------------------------- */

static const struct {
    const char *tag, *sg, *name;
    const char *ta; /* NULL: Pico's "<tag>_ta.bin" */
} k_voices[SPEECH_VOICES] = {
    {"en-US", "en-US_lh0_sg.bin", "English (US)", NULL}, {"en-GB", "en-GB_kh0_sg.bin", "English (UK)", NULL},
    {"de-DE", "de-DE_gl0_sg.bin", "German", NULL},       {"es-ES", "es-ES_zl0_sg.bin", "Spanish", NULL},
    {"fr-FR", "fr-FR_nk0_sg.bin", "French", NULL},       {"it-IT", "it-IT_cm0_sg.bin", "Italian", NULL},
    {SJA_TAG, SJA_VOICE, "Japanese", SJA_DIC}, /* the voice and the dictionary */
};
#define JA_VOICE (SPEECH_VOICES - 1)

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
    if (k_voices[i].ta) {
        snprintf(ta, HAL_FS_PATH_MAX, SPEECH_DIR "/%s", k_voices[i].ta);
    } else {
        snprintf(ta, HAL_FS_PATH_MAX, SPEECH_DIR "/%s_ta.bin", k_voices[i].tag);
    }
    snprintf(sg, HAL_FS_PATH_MAX, SPEECH_DIR "/%s", k_voices[i].sg);
}

/* Each file's size; false if either is missing. */
static bool voice_sizes(int i, uint32_t *ta_size, uint32_t *sg_size)
{
    char ta[HAL_FS_PATH_MAX], sg[HAL_FS_PATH_MAX];
    hal_fs_entry_t a, b;
    voice_paths(i, ta, sg);
    if (hal_fs_stat(ta, &a) != 0 || hal_fs_stat(sg, &b) != 0 || !a.size || !b.size) {
        return false;
    }
    *ta_size = a.size;
    *sg_size = b.size;
    return true;
}

/* Both files' sizes (0 if either is missing). */
static uint32_t voice_size(int i)
{
    uint32_t a, b;
    return voice_sizes(i, &a, &b) ? a + b : 0;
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
    hal_mutex_lock(s_eng); /* the worker's step ends first; it touches s no more */
    s_live = false;
    hal_mutex_unlock(s_eng);
    out_stop();
    if (s->ja) {
        sja_close();
    } else {
        picodata_mark_hook = NULL;
        if (s->sys) {
            pico_terminate(&s->sys); /* engine, resources and all */
        }
        speech_pal_close_all(); /* but not the files it left open (speech_pal.c) */
    }
    if (s->lent_lua) {
        lua_rt_unlend();
    }
    if (s->lent_idx) {
        dbx_unlend();
    }
    size_t mark = s->mark;
    void (*free_fn)(void *) = s->free_fn;
    void (*listen)(int, uint32_t) = s->listen;
    void *block = s->block;
    s = NULL;
    if (free_fn) {
        if (block) {
            free_fn(block);
        }
    } else if (block) {
        os_app_heap_release(mark);
    }
    LOG_I(TAG, "closed");
    if (listen) {
        listen(SPEECH_EV_CLOSED, 0);
    }
}

bool speech_in_app_memory(void)
{
    return s && s->block;
}

bool speech_is_aside(void)
{
    return s && s->listen;
}

bool speech_is_open(void)
{
    return s != NULL;
}

int speech_open(const char *tag)
{
    return speech_open_in(tag, NULL, NULL);
}

/* Pico's three big blocks (speech_pal.c's picopal_mpr_alloc): the smallest planned one that
 * holds it. Pico asks for each once, as the voice opens; it gives them back as it closes, with
 * the rest of the voice's memory (picopal_mpr_free does nothing). */
void *speech_big_alloc(size_t size)
{
    size = (size + 15u) & ~(size_t)15u;
    if (s && size <= 1024u && s->small_used + size <= SMALL) {
        void *p = s->small + s->small_used; /* a small one */
        s->small_used += size;
        return p;
    }
    int best = -1;
    for (int i = 0; s && i < 3; i++) {
        if (!s->blk_used[i] && s->blk[i] && s->blk_size[i] >= size &&
            (best < 0 || s->blk_size[i] < s->blk_size[best])) {
            best = i;
        }
    }
    if (best < 0) {
        LOG_W(TAG, "Pico asked for %lu bytes more", (unsigned long)size);
        return NULL;
    }
    s->blk_used[best] = true;
    return s->blk[best];
}

#define ALIGN16(n) (((n) + 15u) & ~(size_t)15u)

/* Memory lent while it reads: where blocks may go besides the app's own. */
typedef struct {
    uint8_t *at;
    size_t left;
} lend_t;

/* Pico's initialisation with its memory protection on (picoapi.c; not in its header): the
 * files' and engine's blocks then come from picopal_mpr_alloc. */
pico_Status pico_initialize_priv(void *memory, const pico_Uint32 size, pico_Int16 enableMemProt,
                                 pico_System *system);

static void on_ja_piece(int at, int len);

/* Japanese: the state (speech_t) and speech_ja.c's base together in one region, the rest of its
 * memory in up to two more, in small pieces. As Pico's voices: all in the app's memory if it
 * has room (the 16 MB board), else what the Lua arena and the index cache lend, and the app's
 * memory for the rest (the 8 MB board, about 3.2 MB in all). aside: lent memory first. */
static int open_ja(void *(*alloc_fn)(size_t), void (*free_fn)(void *), bool aside)
{
    char dic[HAL_FS_PATH_MAX], voice[HAL_FS_PATH_MAX];
    voice_paths(JA_VOICE, dic, voice);
    if (!voice_size(JA_VOICE)) {
        return SPEECH_NO_VOICE;
    }
    size_t head = ALIGN16(sizeof(speech_t)), base = head + ALIGN16(sja_base());
    size_t need = head + sja_need();
    size_t mark = os_app_heap_mark();
    uint8_t *b = NULL;
    size_t bsize = 0;
    lend_t lent[2] = {{NULL, 0}, {NULL, 0}};
    bool lent_lua = false, lent_idx = false;
    if (!aside) {
        b = alloc_fn ? alloc_fn(need) : os_app_heap_free() >= need + 16 ? os_app_alloc_raw(need) : NULL;
        bsize = b ? need : 0;
    }
    if (!b) {
        size_t sz = 0;
        void *a = lua_rt_lend(&sz);
        if (a) {
            lent[0] = (lend_t){a, sz & ~(size_t)7u};
            lent_lua = true;
        }
        a = dbx_lend(&sz);
        if (a) {
            lent[1] = (lend_t){a, sz & ~(size_t)7u};
            lent_idx = true;
        }
        size_t have = lent[0].left + lent[1].left;
        bool base_fits = lent[0].left >= base || lent[1].left >= base;
        size_t mine = have >= need && base_fits ? 0 : need > have ? need - have : 0;
        if (!base_fits && mine < base) {
            mine = base; /* the base must lie together: in the app's memory then */
        }
        if (mine) {
            b = alloc_fn ? alloc_fn(mine) : os_app_heap_free() >= mine + 16 ? os_app_alloc_raw(mine) : NULL;
            bsize = b ? mine : 0;
        }
        if (mine && !b) {
            if (lent_lua) {
                lua_rt_unlend();
            }
            if (lent_idx) {
                dbx_unlend();
            }
            if (!alloc_fn) {
                os_app_heap_release(mark);
            }
            LOG_W(TAG, "Japanese needs %lu KB of the app's memory", (unsigned long)(mine / 1024));
            return SPEECH_NO_MEMORY;
        }
    }
    /* the regions; the smallest that holds the base goes first */
    sja_mem_t reg[3];
    int nr = 0, first = -1;
    if (b) {
        reg[nr++] = (sja_mem_t){b, bsize};
    }
    for (int j = 0; j < 2; j++) {
        if (lent[j].at && lent[j].left) {
            reg[nr++] = (sja_mem_t){lent[j].at, lent[j].left};
        }
    }
    for (int i = 0; i < nr; i++) {
        if (reg[i].size >= base && (first < 0 || reg[i].size < reg[first].size)) {
            first = i;
        }
    }
    if (first > 0) {
        sja_mem_t t = reg[0];
        reg[0] = reg[first];
        reg[first] = t;
    }
    speech_t *st = (speech_t *)reg[0].at;
    reg[0].at = (uint8_t *)reg[0].at + head;
    reg[0].size -= head;
    memset(st, 0, sizeof(*st));
    s = st;
    s->ja = true;
    s->mark = mark;
    s->block = b;
    s->blk_size[0] = bsize;
    s->free_fn = alloc_fn ? free_fn : NULL;
    s->lent_lua = lent_lua;
    s->lent_idx = lent_idx;
    s->synth = -1;
    s->now = -1;
    s->speed = cfg_get_int("speech.speed", 100);
    snprintf(s->tag, sizeof(s->tag), "%s", SJA_TAG);
    uint64_t t0 = hal_time_ms();
    int err = first < 0 ? SPEECH_NO_MEMORY : sja_open(reg, nr, dic, voice);
    if (err != SPEECH_OK) {
        LOG_W(TAG, "Japanese: %d", err);
        s->ja = false; /* nothing of speech_ja's to close */
        speech_close();
        return err;
    }
    LOG_I(TAG, "%s open in %lu ms (%lu KB of the app's memory%s%s)", SJA_TAG,
          (unsigned long)(hal_time_ms() - t0), (unsigned long)(bsize / 1024),
          lent_lua ? ", the Lua arena's" : "", lent_idx ? ", the index cache's" : "");
    return SPEECH_OK;
}

/* Places the voice's four blocks (the text analysis, the sound, the engine, and its own state
 * with Pico's pool) and opens it. aside: the screen reader's, which leaves the app's memory
 * alone where it can: everything goes into lent memory first. Otherwise all goes into the
 * app's memory if it has room (the 16 MB board), else the biggest blocks into lent memory. */
static int open_voice(const char *tag, void *(*alloc_fn)(size_t), void (*free_fn)(void *),
                      bool aside)
{
    speech_close();
    int v = voice_index(tag);
    if (v == JA_VOICE) {
        return open_ja(alloc_fn, free_fn, aside);
    }
    uint32_t ta_size = 0, sg_size = 0;
    if (v < 0 || !voice_sizes(v, &ta_size, &sg_size)) {
        return SPEECH_NO_VOICE;
    }
    enum { HEAD = 3 };
    size_t need[4] = {ALIGN16(ta_size + SLACK), ALIGN16(sg_size + SLACK), ALIGN16(ENGINE + SLACK),
                      ALIGN16(sizeof(speech_t)) + POOL + SMALL};
    int where[4] = {-1, -1, -1, -1}; /* -1: in the app's block; 0, 1: lent[] */
    lend_t lent[2] = {{NULL, 0}, {NULL, 0}};
    bool lent_lua = false, lent_idx = false;
    size_t mine = need[0] + need[1] + need[2] + need[HEAD];
    size_t mark = os_app_heap_mark();
    uint8_t *b = NULL;
    if (!aside) {
        if (alloc_fn) {
            b = alloc_fn(mine);
        } else if (os_app_heap_free() >= mine + 16) {
            b = os_app_alloc_raw(mine);
        }
    }
    if (!b) {
        size_t sz = 0;
        void *a = lua_rt_lend(&sz);
        if (a) {
            lent[0] = (lend_t){a, sz};
            lent_lua = true;
        }
        a = dbx_lend(&sz);
        if (a) {
            lent[1] = (lend_t){a, sz};
            lent_idx = true;
        }
        /* Biggest first: the engine, the sound or the text analysis, then the state (only
         * when aside: else it stays with the app, which reads it most). */
        int order[4] = {2, 1, 0, HEAD};
        if (need[0] > need[1]) {
            order[1] = 0;
            order[2] = 1;
        }
        mine = 0;
        for (int k = 0; k < 4; k++) {
            int i = order[k], best = -1;
            for (int j = 0; j < 2 && (i != HEAD || aside); j++) {
                if (lent[j].left >= need[i] && (best < 0 || lent[j].left < lent[best].left)) {
                    best = j;
                }
            }
            if (best >= 0) {
                where[i] = best;
                lent[best].left -= need[i];
            } else {
                mine += need[i];
            }
        }
        if (!mine) {
            b = NULL;
        } else if (alloc_fn) {
            b = alloc_fn(mine);
        } else if (os_app_heap_free() >= mine + 16) {
            b = os_app_alloc_raw(mine);
        }
    }
    if (mine && !b) {
        if (lent_lua) {
            lua_rt_unlend();
        }
        if (lent_idx) {
            dbx_unlend();
        }
        if (!alloc_fn) {
            os_app_heap_release(mark);
        }
        LOG_W(TAG, "%s needs %lu KB of the app's memory", tag, (unsigned long)(mine / 1024));
        return SPEECH_NO_MEMORY;
    }
    uint8_t *at = b; /* the app's block: its blocks in order */
    uint8_t *lat[2] = {lent[0].at, lent[1].at};
    uint8_t *blk[4];
    for (int i = 0; i < 4; i++) {
        if (where[i] < 0) {
            blk[i] = at;
            at += need[i];
        } else {
            blk[i] = lat[where[i]];
            lat[where[i]] += need[i];
        }
    }
    s = (speech_t *)(void *)blk[HEAD];
    memset(s, 0, sizeof(*s));
    s->mark = mark;
    s->block = b;
    s->free_fn = alloc_fn ? free_fn : NULL;
    s->lent_lua = lent_lua;
    s->lent_idx = lent_idx;
    s->small = blk[HEAD] + ALIGN16(sizeof(speech_t)) + POOL;
    for (int i = 0; i < 3; i++) {
        s->blk[i] = blk[i];
        s->blk_size[i] = need[i];
    }
    uint8_t *pool = blk[HEAD] + ALIGN16(sizeof(speech_t));
    s->synth = -1;
    s->now = -1;
    s->speed = cfg_get_int("speech.speed", 100);
    snprintf(s->tag, sizeof(s->tag), "%s", tag);
    char ta[HAL_FS_PATH_MAX], sg[HAL_FS_PATH_MAX];
    char ta_name[PICO_RETSTRINGSIZE], sg_name[PICO_RETSTRINGSIZE]; /* Pico writes up to this */
    voice_paths(v, ta, sg);
    uint64_t t0 = hal_time_ms();
    bool ok = pico_initialize_priv(pool, POOL, 1, &s->sys) == PICO_OK &&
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
    LOG_I(TAG, "%s open in %lu ms (%lu KB of the app's memory%s%s)", tag,
          (unsigned long)(hal_time_ms() - t0), (unsigned long)(mine / 1024),
          lent_lua ? ", the Lua arena's" : "", lent_idx ? ", the index cache's" : "");
    return SPEECH_OK;
}

static bool work(void *arg);

/* A voice opened: the worker (started the first time) may make its sound. */
static int opened(int err)
{
    if (err != SPEECH_OK) {
        return err;
    }
    if (!s_tried) {
        s_tried = true;
        s_eng = hal_mutex_new();
        s_mx = hal_mutex_new();
        if (s_eng && s_mx) {
            s_worker = hal_worker_start("speech", work, NULL, WORK_STACK);
        }
        if (!s_worker) {
            s_eng = s_mx = NULL; /* (made once: a port's two locks are not given back) */
        }
        LOG_I(TAG, s_worker ? "sound made by a worker on the other core"
                            : "sound made in the OS's loop");
    }
    hal_mutex_lock(s_eng);
    s_live = true;
    hal_mutex_unlock(s_eng);
    return SPEECH_OK;
}

int speech_open_in(const char *tag, void *(*alloc_fn)(size_t), void (*free_fn)(void *))
{
    return opened(open_voice(tag, alloc_fn, free_fn, false));
}

int speech_open_aside(const char *tag, void *(*alloc_fn)(size_t), void (*free_fn)(void *),
                      void (*listen)(int ev, uint32_t value))
{
    int err = opened(open_voice(tag, alloc_fn, free_fn, true));
    if (err == SPEECH_OK) {
        s->listen = listen;
    }
    return err;
}

void speech_reclaim(void)
{
    if (s && (s->lent_lua || s->lent_idx)) {
        LOG_I(TAG, "its memory is wanted back");
        bool quiet = s->listen != NULL;
        speech_close();
        if (!quiet) {
            evt_post_ctl(EVT_SPEECH, SPEECH_EV_STOPPED, 0);
        }
    }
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
    return s ? s->nparts : 0; /* (only the loop changes it) */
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

static bool say_locked(const char *text, int len, uint32_t tag);

bool speech_say(const char *text, int len, uint32_t tag)
{
    if (s && s->borrowed && !s_aside_saying) {
        stop_sound(); /* the app speaks: the screen reader stops */
        give_back();
    }
    if (!s) {
        return false;
    }
    LOCK();
    bool ok = say_locked(text, len, tag);
    UNLOCK();
    if (ok) {
        hal_worker_wake(s_worker);
    }
    return ok;
}

/* speech_say's queuing, s_mx held. */
static bool say_locked(const char *text, int len, uint32_t tag)
{
    if (s->nparts >= PARTS) {
        return false;
    }
    if (len > SPEECH_PART) {
        len = SPEECH_PART;
        while (len > 0 && ((unsigned char)text[len] & 0xC0) == 0x80) {
            len--; /* not inside a character */
        }
    }
    if (s->ja) { /* Japanese: the text as it is */
        int at0 = text_room(len);
        if (at0 < 0) {
            return false;
        }
        for (int i = 0; i < len; i++) {
            s->text[at0 + i] = text[i] ? text[i] : ' ';
        }
        part_t *p = &s->part[s->nparts++];
        memset(p, 0, sizeof(*p));
        p->at = (uint16_t)at0;
        p->len = (uint16_t)len;
        p->tag = tag;
        if (s->synth < 0) {
            s->synth = s->nparts - 1;
            s->fed = 0;
            s->flushed = false;
        }
        return true;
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


/* The screen reader is done with the app's voice: the app has it as before. */
static void give_back(void)
{
    if (s && s->borrowed) {
        s->borrowed = false;
        s->listen = NULL;
        s->word_on = s->saved_words;
    }
}

void speech_stop(void)
{
    if (s && s->borrowed) {
        stop_sound();
        give_back();
        return;
    }
    stop_sound();
}

bool speech_aside_say(const char *text, int len, void (*listen)(int ev, uint32_t value))
{
    if (!s) {
        return false;
    }
    if (!s->listen) { /* an app's voice: only while it is quiet */
        if (speech_busy()) {
            return false;
        }
        s->saved_words = s->word_on;
        s->borrowed = true;
        s->listen = listen;
    }
    stop_sound(); /* what it was saying is old news */
    s->word_on = false;
    s_aside_saying = true;
    bool ok = speech_say(text, len, 0);
    s_aside_saying = false;
    return ok;
}

void speech_aside_quiet(void)
{
    if (s && s->listen) {
        stop_sound();
        give_back();
    }
}

static void stop_sound(void)
{
    if (!s) {
        return;
    }
    out_stop();
    hal_mutex_lock(s_eng); /* the worker's step ends first */
    LOCK();
    if (s->ja) {
        sja_reset();
    } else {
        pico_resetEngine(s->eng, PICO_RESET_SOFT);
    }
    s->nparts = 0;
    s->synth = -1;
    s->used = s->made; /* the ring's sound is dropped */
    s->now = -1;
    s->mq_n = 0;
    s->word_on = false;
    UNLOCK();
    hal_mutex_unlock(s_eng);
}

/* ---- Making sound ----------------------------------------------------------------------- */

static int ring_free(void)
{
    return RING - (int)(s->made - s->used);
}

/* Pico's hook: a word's mark came out, before the samples made next. */
static void add_mark(int at, int len)
{
    LOCK(); /* (called from inside the engine, which runs without it) */
    if (s && s->synth >= 0 && s->mq_n < MARKS) {
        int k = (s->mq_head + s->mq_n++) % MARKS;
        s->mq[k].sample = s->made;
        s->mq[k].tag = s->part[s->synth].tag;
        s->mq[k].at = (uint16_t)at;
        s->mq[k].len = (uint16_t)len;
    }
    UNLOCK();
}

static void on_mark(const char *name)
{
    int at = 0, len = 0;
    if (s && sscanf(name, "%d.%d", &at, &len) == 2) {
        add_mark(at, len);
    }
}

/* speech_ja's news: a piece of the part (its place in it) is about to be heard, from the
 * sample made next. Japanese has no spaces between words: the piece stands for the word. */
static void on_ja_piece(int at, int len)
{
    add_mark(at, len);
}

/* The part made: on to the next one queued. s_mx held. */
static void part_done(void)
{
    int next = s->synth + 1;
    s->synth = next < s->nparts ? next : -1;
    s->fed = 0;
    s->flushed = false;
}

static void add_samples(const int16_t *buf, int n)
{
    for (int i = 0; i < n; i++) {
        s->ring[s->made++ % RING] = buf[i];
    }
}

/* One step of making sound; false when there is nothing to make or no room for it. The engine
 * runs without s_mx (on the worker, with s_eng held, or in the loop): what it reads is copied
 * into s->work first, and what it made is put in place after. */
static bool synthesize(void)
{
    LOCK();
    if (s->synth < 0 || ring_free() < 256) {
        UNLOCK();
        return false;
    }
    part_t *p = &s->part[s->synth];
    if (!p->made) {
        p->made = true;
        p->start = s->made;
    }
    int cap = ring_free(), nin = 0, len = p->len, fed = s->fed;
    bool flushed = s->flushed, ja = s->ja;
    if (ja ? !flushed : fed < len) {
        nin = ja ? len : len - fed;
        memcpy(s->work, s->text + p->at + (ja ? 0 : fed), (size_t)nin);
    }
    if (ja) {
        s->flushed = true; /* (flushed: given to speech_ja) */
    }
    UNLOCK();
    int16_t buf[128];
    cap = cap > 128 ? 128 : cap;
    if (ja) {
        if (nin) {
            sja_set_speed(s->speed);
            sja_say(s->work, nin, on_ja_piece);
        }
        int got = 0;
        int r = sja_step(buf, cap, &got);
        LOCK();
        add_samples(buf, got);
        if (r < 0) {
            s->ja_broken = true;
            s->synth = -1;
        } else if (r == 0) { /* the part is all made */
            part_done();
        }
        UNLOCK();
        return r >= 0;
    }
    pico_Int16 took = 0;
    if (nin &&
        pico_putTextUtf8(s->eng, (const pico_Char *)s->work, (pico_Int16)nin, &took) != PICO_OK) {
        took = (pico_Int16)nin; /* skip it */
    }
    fed += took;
    bool now_flushed = false;
    if (fed >= len && !flushed) {
        pico_Int16 t = 0;
        const pico_Char end = 0; /* a NUL: say all of it now */
        pico_putTextUtf8(s->eng, &end, 1, &t);
        now_flushed = t == 1;
    }
    pico_Int16 got = 0, type = 0;
    int st = pico_getData(s->eng, buf, sizeof(buf), &got, &type);
    if (st != PICO_STEP_BUSY && st != PICO_STEP_IDLE) {
        LOG_W(TAG, "Pico error %d", st);
        pico_resetEngine(s->eng, PICO_RESET_FULL);
    }
    LOCK();
    s->fed = fed;
    s->flushed = flushed || now_flushed;
    add_samples(buf, got / 2);
    if (st != PICO_STEP_BUSY && (s->flushed || st != PICO_STEP_IDLE)) {
        part_done(); /* the part is all made */
    }
    UNLOCK();
    return true;
}

/* The worker: a step at a time while there is sound to make and room for it. */
static bool work(void *arg)
{
    (void)arg;
    hal_mutex_lock(s_eng);
    bool live = s_live, more = false;
    if (live) {
        LOCK();
        bool broken = s->ja_broken;
        UNLOCK();
        more = !broken && synthesize();
    }
    hal_mutex_unlock(s_eng);
    if (live && !more) { /* the ring full, the parts made, or broken: the loop plays or ends (it also
                          * looks every 20 ms while the output has not started) */
        hal_signal_event();
    }
    return more;
}

static void post(int ev, uint32_t value)
{
    if (s && s->listen) {
        void (*fn)(int, uint32_t) = s->listen;
        if (s->borrowed && (ev == SPEECH_EV_DONE || ev == SPEECH_EV_STOPPED)) {
            give_back(); /* said: the app's voice is its own again */
        }
        fn(ev, value); /* the screen reader's: no app hears it */
    } else {
        evt_post_ctl(EVT_SPEECH, (unsigned)ev, (int)value);
    }
}

/* Output frames heard so far, in samples made. */
static uint32_t heard(void)
{
    return s->out_base + aout_played() / 3;
}

/* News found under s_mx, posted once it is let go (a listener may speak, or stop). */
typedef struct {
    int n;
    int ev[4];
    uint32_t value[4];
} news_t;

static void news(news_t *nw, int ev, uint32_t value)
{
    if (nw->n < 4) {
        nw->ev[nw->n] = ev;
        nw->value[nw->n++] = value;
    }
}

/* Which part is heard now: says so when it changes, drops the parts heard. s_mx held. */
static void follow(news_t *nw)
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
        news(nw, SPEECH_EV_NOW, s->part[0].tag);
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
        news(nw, SPEECH_EV_WORD, s->word_tag);
    }
}

static void pump(void)
{
    if (!s) {
        return;
    }
    news_t nw = {0};
    LOCK();
    if (!s->out_on && s->made > s->used) {
        media_other_sound(); /* music pauses */
        if (!aout_start()) {
            UNLOCK();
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
        UNLOCK();
        return;
    }
    int16_t lr[OUT_CHUNK * 2];
    uint32_t used0 = s->used;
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
    follow(&nw);
    /* everything said: let the output go once the last of it is heard */
    if (s->synth < 0 && s->used >= s->made && heard() >= s->made) {
        out_stop();
        s->nparts = 0;
        s->now = -1;
        s->word_on = false;
        news(&nw, SPEECH_EV_DONE, 0);
    }
    bool room = s->used != used0 && s->synth >= 0;
    UNLOCK();
    if (room) {
        hal_worker_wake(s_worker); /* room in the ring: more can be made */
    }
    for (int i = 0; i < nw.n && s; i++) {
        post(nw.ev[i], nw.value[i]);
    }
}

void speech_tick(void)
{
    if (!s) {
        return;
    }
    LOCK();
    bool idle = s->synth < 0 && !s->out_on && s->made == s->used;
    UNLOCK();
    if (idle) {
        return;
    }
    if (!s_worker) { /* made here, a little a tick */
        uint64_t t0 = hal_time_ms();
        for (int i = 0; i < STEPS && hal_time_ms() - t0 < BUDGET_MS && synthesize(); i++) {
        }
    }
    LOCK();
    bool broken = s->ja_broken;
    UNLOCK();
    if (broken) { /* out of memory while making Japanese: the voice is let go */
        LOG_W(TAG, "Japanese ran out of memory: closed");
        out_stop();
        post(SPEECH_EV_STOPPED, 0);
        speech_close();
        return;
    }
    pump();
}

int32_t speech_wait_ms(void)
{
    if (!s) {
        return -1;
    }
    LOCK();
    int32_t ms;
    if (!s_worker && s->synth >= 0 && ring_free() >= 256) {
        ms = 0; /* more to make, and room for it */
    } else if (s_worker && s->synth >= 0 && !s->out_on) {
        ms = 20; /* the worker is making the first of it (it says when) */
    } else {
        ms = s->out_on || s->made > s->used ? 20 : -1; /* the parts heard, the end */
    }
    UNLOCK();
    return ms;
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

/* ---- Bring-up (port/common/bringup.c) ---------------------------------------------------- */

int speech_bench(const char *tag, speech_bench_t *out)
{
    memset(out, 0, sizeof(*out));
    if (s) {
        return SPEECH_BUSY; /* an app's or the screen reader's voice: not now */
    }
    tag = tag ? tag : speech_voice_for_user();
    if (!tag) {
        return SPEECH_NO_VOICE;
    }
    snprintf(out->tag, sizeof(out->tag), "%s", tag);
    uint64_t t0 = hal_time_ms();
    int err = open_voice(tag, NULL, NULL, false);
    if (err != SPEECH_OK) {
        return err;
    }
    out->open_ms = (uint32_t)(hal_time_ms() - t0);
    out->app_kb = (uint32_t)(s->block ? (s->blk_size[0] + s->blk_size[1] + s->blk_size[2]) / 1024 : 0);
    out->lent = s->lent_lua || s->lent_idx;
    /* A sentence of the kind read aloud, made without playing: its sound's length against the
     * time it took (below 1.0 it keeps up with the speaker). */
    static const char k_text[] =
        "The keeper climbed the long stair every evening at dusk, trimmed the wick and polished "
        "the great lens, so that ships far out on the dark water would see the light and know "
        "where the rocks were.";
    static const char k_text_ja[] =
        "灯台守は毎晩夕暮れに長い階段を上り、芯を整えて大きなレンズを磨いた。"
        "そうすれば、暗い海のずっと沖にいる船にも光が見え、岩の場所が分かるからだ。";
    uint64_t t1 = hal_time_ms();
    uint32_t samples = 0;
    size_t at = 0, len = sizeof(k_text); /* the NUL ends the sentence */
    if (s->ja) {
        sja_say(k_text_ja, (int)sizeof(k_text_ja) - 1, NULL);
        int16_t buf[128];
        int got = 0, r;
        while ((r = sja_step(buf, 128, &got)) == 1) {
            samples += (uint32_t)got;
        }
        samples += (uint32_t)got;
        out->peak_kb = (uint32_t)(sja_peak() / 1024);
        at = len; /* not Pico's */
    }
    while (at < len) {
        pico_Int16 took = 0;
        if (pico_putTextUtf8(s->eng, (const pico_Char *)k_text + at, (pico_Int16)(len - at), &took) !=
            PICO_OK) {
            break;
        }
        at += (size_t)took;
        for (;;) {
            int16_t buf[128];
            pico_Int16 got = 0, type = 0;
            int st = pico_getData(s->eng, buf, sizeof(buf), &got, &type);
            samples += (uint32_t)got / 2;
            if (st != PICO_STEP_BUSY) {
                break;
            }
        }
    }
    out->make_ms = (uint32_t)(hal_time_ms() - t1);
    out->sound_ms = samples / (RATE / 1000);
    speech_close();
    return out->sound_ms ? SPEECH_OK : SPEECH_BAD_VOICE;
}
