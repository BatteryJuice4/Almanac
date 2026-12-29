/*
 * pda_mic.c — pda.h revision 39: a card app listens to the microphone, built in or a
 * module's (os/audio.h), as 16-bit samples. The manifest's "mic": true, then the user's
 * answer, asked once (os/app_perm.h). The microphone is on only between pda_mic_open() and
 * pda_mic_close(), or until the app stops; its memory is the app's.
 */
#include "os/pda_mic.h"

#include <string.h>

#include "hal.h"
#include "os/app_perm.h"
#include "os/audio.h"
#include "os/part.h"
#include "os/pda_play.h"

_Static_assert(AUD_RATE == PDA_MIC_RATE, "pda.h promises the rate");

#define RING 8192 /* samples kept for the app: half a second (16 KB) */

static void *s_mem; /* the session, then the ring; NULL: not listening */
static int s_news;  /* PDA_EVT_MIC to send: 1 sound waits, or a PDA_E_* */
static bool s_got;

static bool asks(const pkg_info_t *info)
{
    return info->mic;
}

static const app_perm_t s_perm = {
    "mic", PDA_MIC_PERM_FILE, "Microphone",
    "Allow %s to use the microphone while it's open? You can change this later in the app's Info.",
    asks};

int pda_mic_perm(const char *id)
{
    return app_perm_get(&s_perm, id);
}

void pda_mic_set_perm(const char *id, int allowed)
{
    app_perm_set(&s_perm, id, allowed);
}

static int16_t *ring(void)
{
    return (int16_t *)((uint8_t *)s_mem + ((audio_mem_size() + 7) & ~(size_t)7));
}

static void listener(audio_ev_t ev)
{
    switch (ev) {
    case AUDIO_EV_INFO: /* it answered (again, after it was plugged in) */
        if (!audio_listen(ring(), RING, 50)) {
            s_news = PDA_E_NOENT;
            s_got = true;
        }
        break;
    case AUDIO_EV_LEVEL:
        s_news = 1;
        s_got = true;
        break;
    case AUDIO_EV_ERROR:
        s_news = PDA_E_IO;
        s_got = true;
        break;
    default:
        break;
    }
}

int pda_mic_open(void)
{
    if (s_mem) {
        return PDA_OK;
    }
    if (part_src(PDA_FEAT_MICROPHONE) == PDA_HERE_NO) {
        return PDA_E_NOENT;
    }
    if (pda_play_on()) {
        return PDA_E_BUSY; /* one link: a sound plays */
    }
    if (!app_perm_allowed(&s_perm)) {
        return PDA_E_DENIED;
    }
    void *mem = pda_malloc(((audio_mem_size() + 7) & ~(size_t)7) + RING * sizeof(int16_t));
    if (!mem) {
        return PDA_E_NOMEM;
    }
    s_mem = mem;
    s_got = false;
    part_keep_on(PDA_FEAT_MICROPHONE, true);
    audio_open(s_mem, audio_mem_size(), listener);
    return PDA_OK;
}

void pda_mic_close(void)
{
    if (!s_mem) {
        return;
    }
    audio_close();
    part_keep_on(PDA_FEAT_MICROPHONE, false);
    pda_free(s_mem);
    s_mem = NULL;
    s_got = false;
}

int pda_mic_read(int16_t *out, int max)
{
    if (!s_mem) {
        return PDA_E_NOENT;
    }
    if (max < 0 || (max && !out)) {
        return PDA_E_INVAL;
    }
    return audio_heard(out, max);
}

int pda_mic_level(void)
{
    return s_mem ? audio_level() : 0;
}

void pda_mic_handle(const evt_t *e)
{
    if (!s_mem) {
        return;
    }
    audio_handle(e);
    if (part_src(PDA_FEAT_MICROPHONE) == PDA_HERE_NO) {
        s_news = PDA_E_NOENT;
        s_got = true;
    }
}

bool pda_mic_owns(const evt_t *e)
{
    return s_mem && e->ctl.id == HAL_EXP_EV_UART;
}

bool pda_mic_news(pda_event_t *out)
{
    if (!s_mem || !s_got) {
        return false;
    }
    s_got = false;
    memset(out, 0, sizeof(*out));
    out->type = PDA_EVT_MIC;
    out->value = s_news == 1 ? audio_heard(NULL, 0) : s_news;
    if (s_news < 0) {
        pda_mic_close(); /* it is over: the app may open it again */
    }
    return true;
}

void pda_mic_remind(void)
{
    if (s_mem && s_got) {
        evt_post_ctl(EVT_EXP, 0, 0); /* no part's: it reaches the app's loop */
    }
}

bool pda_mic_on(void)
{
    return s_mem != NULL;
}

void pda_mic_app_stopped(void)
{
    pda_mic_close();
}
