/*
 * pda_play.c — pda.h revision 49: a card app plays a WAV file (IMA ADPCM or 16-bit PCM, one
 * channel) on the speaker, built in or a module's, headphones or Bluetooth headphones (wherever
 * os/aout.h sends sound), through the audio service (os/audio.h). A sound stopped because the
 * output changed counts as ended (PDA_EVT_PLAYED, PDA_OK).
 * Its session takes the app's memory while a sound plays and is closed when it ends, so the
 * speaker's link is off again. One sound at a time; the microphone and playing share the
 * link, so each refuses while the other is on (PDA_E_BUSY). Never while the device is off.
 */
#include "os/pda_play.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/aout.h"
#include "os/audio.h"
#include "os/cfg.h"
#include "os/os.h"
#include "os/part.h"
#include "os/pda_mic.h"

static void *s_mem;      /* the session; NULL: not playing */
static char s_path[160]; /* waiting for the module to answer */
static int s_volume;
static bool s_started;
static int s_news; /* PDA_EVT_PLAYED to send: 0 the end, or a PDA_E_* */
static bool s_got;

static void finish(int news)
{
    s_news = news;
    s_got = true;
}

static void listener(audio_ev_t ev)
{
    switch (ev) {
    case AUDIO_EV_INFO: /* it answered: play what waits */
        if (!s_started && s_path[0]) {
            if (audio_play(s_path, 0, s_volume)) {
                s_started = true;
            } else {
                finish(audio_can_play() ? PDA_E_FORMAT : PDA_E_NOENT);
            }
        }
        break;
    case AUDIO_EV_PLAYED:
        finish(PDA_OK);
        break;
    case AUDIO_EV_PAUSED: /* the output changed, or the headphones' pause button */
        finish(aout_src() == PDA_HERE_NO ? PDA_E_NOENT : PDA_OK); /* no speaker left at all */
        break;
    case AUDIO_EV_ERROR:
        finish(PDA_E_IO);
        break;
    default:
        break;
    }
}

static void close_session(void)
{
    if (!s_mem) {
        return;
    }
    audio_close();
    part_keep_on(PDA_FEAT_SPEAKER, false);
    pda_free(s_mem);
    s_mem = NULL;
    s_path[0] = 0;
    s_started = false;
}

bool pda_play_on(void)
{
    return s_mem != NULL;
}

int pda_play_path(const char *path, int volume)
{
    if (os_background()) {
        return PDA_E_DENIED;
    }
    if (pda_mic_on()) {
        return PDA_E_BUSY;
    }
    if (aout_src() == PDA_HERE_NO) {
        return PDA_E_NOENT;
    }
    if (strlen(path) >= sizeof(s_path)) {
        return PDA_E_INVAL;
    }
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return PDA_E_NOENT;
    }
    hal_fs_close(fd);
    if (volume < 0) {
        volume = cfg_get_int("voice.volume", 70); /* the speaker's, Settings > Sounds */
    }
    volume = volume > 100 ? 100 : volume;
    close_session(); /* one sound at a time: the last one stops */
    s_got = false;
    void *mem = pda_malloc(audio_mem_size());
    if (!mem) {
        return PDA_E_NOMEM;
    }
    s_mem = mem;
    snprintf(s_path, sizeof(s_path), "%s", path);
    s_volume = volume;
    s_started = false;
    bool module = aout_current() == AOUT_MODULE;
    if (module) {
        part_keep_on(PDA_FEAT_SPEAKER, true);
    }
    audio_open(s_mem, audio_mem_size(), listener);
    if (audio_ready() || !module) { /* another output needs no answer */
        listener(AUDIO_EV_INFO);
    }
    if (s_got && s_news < 0) { /* refused at once: say so now, not by an event */
        int rc = s_news;
        s_got = false;
        close_session();
        return rc;
    }
    return PDA_OK;
}

void pda_play_stop(void)
{
    s_got = false;
    close_session();
}

int pda_play_position(void)
{
    if (!s_mem || s_got) {
        return -1;
    }
    return s_started ? (int)audio_play_ms() : 0;
}

void pda_play_handle(const evt_t *e)
{
    if (!s_mem) {
        return;
    }
    audio_handle(e);
    if (!s_got && aout_src() == PDA_HERE_NO) {
        finish(PDA_E_NOENT); /* the module was taken out */
    }
}

bool pda_play_owns(const evt_t *e)
{
    return s_mem && e->ctl.id == HAL_EXP_EV_UART;
}

bool pda_play_news(pda_event_t *out)
{
    if (!s_mem || !s_got) {
        return false;
    }
    s_got = false;
    memset(out, 0, sizeof(*out));
    out->type = PDA_EVT_PLAYED;
    out->value = (int16_t)s_news;
    close_session(); /* over: the speaker's link goes off */
    return true;
}

void pda_play_remind(void)
{
    if (s_mem && s_got) {
        evt_post_ctl(EVT_EXP, 0, 0); /* no part's: it reaches the app's loop */
    }
}

void pda_play_app_stopped(void)
{
    s_got = false;
    close_session();
}
