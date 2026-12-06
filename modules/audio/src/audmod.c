/*
 * audmod.c — the audio link's module side (audmod.h).
 */
#include "audmod.h"

#include <string.h>

static void send(audmod_t *m, uint8_t type, const uint8_t *p, int len)
{
    uint8_t f[CAM_FRAME_MAX];
    int n = cam_frame(type, m->seq++, p, len, f);
    if (n > 0) {
        m->hw.send(m->hw.ctx, f, n);
    }
}

static void power(audmod_t *m)
{
    if (m->hw.power) {
        m->hw.power(m->hw.ctx, m->rec, m->play);
    }
}

static void error(audmod_t *m, uint8_t code, const char *text)
{
    uint8_t p[64];
    size_t n = strlen(text);
    if (n > sizeof(p) - 1) {
        n = sizeof(p) - 1;
    }
    p[0] = code;
    memcpy(p + 1, text, n);
    send(m, AUD_ERROR, p, (int)n + 1);
}

/* When block k of a stream that started at `start` is due (ms). */
static uint32_t due(uint32_t start, uint32_t k, uint32_t rate)
{
    return start + (uint32_t)((uint64_t)k * ADPCM_SAMPLES * 1000u / rate);
}

static void credit(audmod_t *m)
{
    aud_credit_t c = {m->last, (uint8_t)(AUDMOD_QUEUE - m->qcount), m->played};
    uint8_t p[8];
    send(m, AUD_CREDIT, p, aud_pack_credit(&c, p));
}

static void done(audmod_t *m)
{
    uint8_t p[2];
    cam_put16(p, m->played);
    m->play = m->ending = m->sounding = false;
    m->qcount = m->qhead = 0;
    power(m);
    send(m, AUD_DONE, p, 2);
}

void audmod_reset(audmod_t *m)
{
    cam_rx_init(&m->rx);
    m->rec = m->play = m->ending = m->sounding = false;
    m->qcount = m->qhead = 0;
    power(m);
}

void audmod_init(audmod_t *m, const audmod_hw_t *hw, uint8_t caps, const char *name,
                 const char *firmware)
{
    memset(m, 0, sizeof(*m));
    m->hw = *hw;
    m->caps = caps;
    m->name = name;
    m->firmware = firmware;
    m->volume = 70;
    audmod_reset(m);
}

bool audmod_frame(audmod_t *m, uint8_t type, const uint8_t *p, int len, uint32_t now)
{
    if (!aud_is_type(type)) {
        return false;
    }
    switch (type) {
    case AUD_HELLO: {
        aud_info_t in = {AUD_PROTO_VERSION, m->caps, AUD_RATE, "", ""};
        strncpy(in.name, m->name, AUD_NAME_MAX);
        strncpy(in.firmware, m->firmware, AUD_NAME_MAX);
        uint8_t b[64];
        send(m, AUD_INFO, b, aud_pack_info(&in, b));
        break;
    }
    case AUD_RECORD:
        if (len < 2) {
            error(m, AUD_ERR_REQUEST, "bad RECORD");
        } else if (p[0] && !(m->caps & AUD_CAP_RECORD)) {
            error(m, AUD_ERR_MIC, "no microphone");
        } else {
            m->rec = p[0] != 0;
            m->gain = p[1] > 100 ? 100 : p[1];
            m->rec_n = 0;
            m->rec_blocks = 0;
            m->rec_start = now;
            m->enc.index = 0;
            power(m);
        }
        break;
    case AUD_PLAY:
        if (len < 5) {
            error(m, AUD_ERR_REQUEST, "bad PLAY");
        } else if (!(m->caps & AUD_CAP_PLAY)) {
            error(m, AUD_ERR_SPEAKER, "no speaker");
        } else {
            m->volume = p[0] > 100 ? 100 : p[0];
            m->rate = cam_get32(p + 1);
            if (m->rate < 4000 || m->rate > 48000) {
                m->rate = AUD_RATE;
            }
            m->play = true;
            m->ending = m->sounding = false;
            m->qcount = m->qhead = 0;
            m->last = 0xFFFF; /* nothing taken yet: the PDA's first DATA is 0 */
            m->played = 0;
            power(m);
            credit(m);
        }
        break;
    case AUD_DATA: {
        uint16_t n;
        const uint8_t *b;
        int blen;
        if (!m->play || m->ending || !aud_unpack_data(p, len, &n, &b, &blen)) {
            break; /* late, or damaged: the PDA goes on from the next CREDIT */
        }
        m->last = n;
        if (m->qcount < AUDMOD_QUEUE) {
            int at = (m->qhead + m->qcount) % AUDMOD_QUEUE;
            memcpy(m->q[at], b, (size_t)blen);
            m->qlen[at] = (uint16_t)blen;
            m->qcount++;
        }
        break;
    }
    case AUD_END:
        if (m->play) {
            m->ending = true;
        }
        break;
    case AUD_STOP:
        if (m->play) {
            done(m);
        }
        break;
    case AUD_VOLUME:
        if (len >= 1) {
            m->volume = p[0] > 100 ? 100 : p[0];
        }
        break;
    default:
        break; /* the module's own types (0x90..) coming back: ignored */
    }
    return true;
}

void audmod_rx(audmod_t *m, const uint8_t *data, int len, uint32_t now)
{
    for (int i = 0; i < len; i++) {
        if (cam_rx_byte(&m->rx, data[i])) {
            audmod_frame(m, m->rx.type, m->rx.payload, m->rx.len, now);
        }
    }
}

int32_t audmod_next_ms(const audmod_t *m, uint32_t now)
{
    int32_t best = -1;
    if (m->rec) {
        int32_t d = (int32_t)(due(m->rec_start, m->rec_blocks + 1, AUD_RATE) - now);
        best = d < 0 ? 0 : d;
    }
    if (m->play && (m->qcount || m->sounding || m->ending)) {
        int32_t d = m->sounding ? (int32_t)(m->play_at - now) : 0;
        d = d < 0 ? 0 : d;
        if (best < 0 || d < best) {
            best = d;
        }
    }
    return best;
}

static void record_due(audmod_t *m, uint32_t now)
{
    static int16_t pcm[ADPCM_SAMPLES];
    uint8_t block[ADPCM_BLOCK], p[3 + ADPCM_BLOCK];
    int tries = 0;
    while (m->rec && (int32_t)(now - due(m->rec_start, m->rec_blocks + 1, AUD_RATE)) >= 0 &&
           tries++ < 8) {
        int got = m->hw.mic(m->hw.ctx, pcm, ADPCM_SAMPLES);
        if (got < 0) {
            got = 0;
        }
        memset(pcm + got, 0, (size_t)(ADPCM_SAMPLES - got) * sizeof(pcm[0]));
        /* Gain: 50 leaves the sound as it is, 100 is four times louder, 0 a quarter. */
        int mul = m->gain <= 50 ? 64 + m->gain * 192 / 50 : 256 + (m->gain - 50) * 768 / 50;
        for (int i = 0; i < ADPCM_SAMPLES; i++) {
            int v = pcm[i] * mul / 256;
            pcm[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        adpcm_encode(&m->enc, pcm, block);
        send(m, AUD_BLOCK, p,
             aud_pack_block(m->rec_n++, (uint8_t)adpcm_peak(pcm, ADPCM_SAMPLES), block, p));
        m->rec_blocks++;
    }
}

static void play_due(audmod_t *m, uint32_t now)
{
    static int16_t pcm[ADPCM_SAMPLES];
    if (m->sounding && (int32_t)(now - m->play_at) < 0) {
        return;
    }
    if (m->sounding && !m->qcount) {
        m->sounding = false; /* ran dry: the next block starts afresh */
    }
    if (!m->qcount) {
        if (m->ending) {
            done(m);
        }
        return;
    }
    int at = m->qhead;
    int n = adpcm_decode(m->q[at], m->qlen[at], pcm);
    m->qhead = (m->qhead + 1) % AUDMOD_QUEUE;
    m->qcount--;
    if (n > 0) {
        for (int i = 0; i < n; i++) {
            pcm[i] = (int16_t)(pcm[i] * m->volume / 100);
        }
        m->hw.speaker(m->hw.ctx, pcm, n, m->rate);
    }
    if (!m->sounding) {
        m->play_start = now;
        m->play_samples = 0;
    }
    m->play_samples += (uint32_t)(n > 0 ? n : 0);
    m->play_at = m->play_start + (uint32_t)((uint64_t)m->play_samples * 1000u / m->rate);
    m->sounding = true;
    m->played++;
    credit(m);
}

void audmod_tick(audmod_t *m, uint32_t now)
{
    record_due(m, now);
    if (m->play) {
        play_due(m, now);
    }
}
