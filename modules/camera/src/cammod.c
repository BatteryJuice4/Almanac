/*
 * cammod.c — the camera link's module side (cammod.h).
 */
#include "cammod.h"

#include <string.h>

#include "os/crc32.h"

void cammod_init(cammod_t *m, const cammod_hw_t *hw, const cam_info_t *info, bool stream)
{
    memset(m, 0, sizeof(*m));
    m->hw = *hw;
    m->info = *info;
    m->stream = stream;
    cam_rx_init(&m->rx);
}

static void send_msg(cammod_t *m, uint8_t type, const uint8_t *p, int len, uint32_t now)
{
    m->last_n = cam_frame(type, ++m->seq, p, len, m->last);
    if (m->last_n > 0) {
        m->waiting = true;
        m->sent_at = now;
        m->hw.send(m->hw.ctx, m->last, m->last_n);
    }
}

static void send_info(cammod_t *m, uint32_t now)
{
    uint8_t p[64];
    send_msg(m, CAM_INFO, p, cam_pack_info(&m->info, p), now);
}

static void pump(cammod_t *m, uint32_t now);

static void set_error(cammod_t *m, uint8_t code, const char *msg)
{
    m->err_pending = true;
    m->err_code = code;
    strncpy(m->err_msg, msg, sizeof(m->err_msg) - 1);
    m->err_msg[sizeof(m->err_msg) - 1] = 0;
}

static void send_error(cammod_t *m, uint32_t now)
{
    uint8_t p[2 + sizeof(m->err_msg)];
    int l = (int)strlen(m->err_msg);
    m->err_pending = false;
    p[0] = m->err_code;
    p[1] = (uint8_t)l;
    memcpy(p + 2, m->err_msg, (size_t)l);
    send_msg(m, CAM_ERROR, p, 2 + l, now);
}

void cammod_error(cammod_t *m, uint8_t code, const char *msg, uint32_t now)
{
    set_error(m, code, msg);
    pump(m, now);
}

int cammod_jpeg_q(int quality)
{
    quality = quality < 1 ? 1 : quality > 100 ? 100 : quality;
    return 4 + (100 - quality) * 59 / 99; /* 100 -> 4, 1 -> 63 (below 4 the files balloon) */
}

void cammod_dither(cammod_t *m, const uint8_t *pix, int pw, int ph, int w, int h)
{
    int stride = (w + 7) / 8;
    memset(m->frame, 0, (size_t)(stride * h));
    memset(m->err, 0, sizeof(m->err));
    for (int y = 0; y < h; y++) {
        int16_t *cur = m->err[y & 1], *next = m->err[(y + 1) & 1];
        memset(next, 0, sizeof(m->err[0]));
        for (int x = 0; x < w; x++) {
            int g = 128; /* no picture: grey, which dithers to a fine pattern */
            if (pix) {
                /* scale to cover: the larger of the two ratios, the rest cropped */
                long sx, sy;
                if ((long)pw * h > (long)ph * w) { /* wider: crop the sides */
                    long vw = (long)ph * w / h;
                    sx = (pw - vw) / 2 + (long)x * vw / w;
                    sy = (long)y * ph / h;
                } else {
                    long vh = (long)pw * h / w;
                    sx = (long)x * pw / w;
                    sy = (ph - vh) / 2 + (long)y * vh / h;
                }
                g = pix[sy * pw + sx];
            }
            int v = g + cur[x + 1] / 16;
            int out = v < 128 ? 0 : 255;
            if (!out) {
                m->frame[y * stride + x / 8] |= (uint8_t)(0x80 >> (x & 7)); /* 1 = black */
            }
            int e = v - out;
            cur[x + 2] += (int16_t)(e * 7);
            next[x] += (int16_t)(e * 3);
            next[x + 1] += (int16_t)(e * 5);
            next[x + 2] += (int16_t)e;
        }
    }
}

static void start_frame(cammod_t *m)
{
    if (!m->pw) {
        return;
    }
    if (m->job != CAMMOD_JOB_NONE || m->waiting) {
        m->frame_again = true;
        return;
    }
    const uint8_t *pix = NULL;
    int w = 0, h = 0;
    bool got = m->hw.grey && m->hw.grey(m->hw.ctx, &pix, &w, &h) && pix && w > 0 && h > 0;
    cammod_dither(m, got ? pix : NULL, w, h, m->pw, m->ph);
    if (got && m->hw.grey_done) {
        m->hw.grey_done(m->hw.ctx);
    }
    m->job = CAMMOD_JOB_FRAME;
    m->at = 0;
    m->frame_no++;
}

static void start_photo(cammod_t *m, uint32_t now)
{
    m->capture = false;
    m->jpg = NULL;
    m->jpg_n = 0;
    if (!m->hw.photo ||
        !m->hw.photo(m->hw.ctx, m->cap_w, m->cap_h, m->cap_q, &m->jpg, &m->jpg_n, &m->jpg_w,
                     &m->jpg_h) ||
        !m->jpg || m->jpg_n == 0) {
        set_error(m, CAM_ERR_PHOTO, m->no_camera ? "No camera" : "Capture failed");
        m->frame_again = m->pw > 0;
        return;
    }
    m->job = CAMMOD_JOB_PHOTO;
    m->photo_step = 0;
}

/* Sends the current job's next message, or starts the next job. */
static void pump(cammod_t *m, uint32_t now)
{
    uint8_t p[CAM_PAYLOAD_MAX];
    while (!m->waiting) {
        switch (m->job) {
        case CAMMOD_JOB_FRAME: {
            int rows = cam_strip_rows(m->pw);
            if (m->at >= m->ph) {
                m->job = CAMMOD_JOB_NONE;
                m->frame_again = m->frame_again || (m->stream && m->pw > 0);
                continue;
            }
            if (rows > m->ph - m->at) {
                rows = m->ph - m->at;
            }
            int stride = (m->pw + 7) / 8;
            cam_strip_t st = {m->frame_no,     (uint16_t)m->at, (uint16_t)rows,
                              (uint16_t)m->pw, (uint16_t)m->ph, m->frame + m->at * stride};
            m->at += rows;
            send_msg(m, CAM_FRAME, p, cam_pack_strip(&st, p), now);
            break;
        }
        case CAMMOD_JOB_PHOTO:
            if (m->photo_step == 0) {
                cam_put32(p, m->jpg_n);
                cam_put16(p + 4, m->jpg_w);
                cam_put16(p + 6, m->jpg_h);
                m->photo_step = 1;
                m->at = 0;
                send_msg(m, CAM_PHOTO_BEGIN, p, 8, now);
            } else if (m->photo_step == 1 && (uint32_t)m->at < m->jpg_n) {
                uint32_t left = m->jpg_n - (uint32_t)m->at;
                int n = left < CAM_PHOTO_CHUNK ? (int)left : CAM_PHOTO_CHUNK;
                cam_put32(p, (uint32_t)m->at);
                memcpy(p + 4, m->jpg + m->at, (size_t)n);
                m->at += n;
                send_msg(m, CAM_PHOTO_DATA, p, 4 + n, now);
            } else if (m->photo_step == 1) {
                cam_put32(p, crc32_update(0, m->jpg, (int)m->jpg_n));
                m->photo_step = 2;
                send_msg(m, CAM_PHOTO_END, p, 4, now);
            } else {
                if (m->hw.photo_done) {
                    m->hw.photo_done(m->hw.ctx);
                }
                m->jpg = NULL;
                m->job = CAMMOD_JOB_NONE;
                m->frame_again = m->pw > 0; /* the viewfinder goes on */
            }
            break;
        case CAMMOD_JOB_CODE: {
            if (m->at >= m->code_n && m->code_n > 0) {
                m->job = CAMMOD_JOB_NONE;
                continue;
            }
            int n =
                m->code_n - m->at < CAM_PAYLOAD_MAX - 2 ? m->code_n - m->at : CAM_PAYLOAD_MAX - 2;
            p[0] = m->code_sym;
            p[1] = m->at + n < m->code_n ? 1 : 0; /* more follows */
            memcpy(p + 2, m->code + m->at, (size_t)n);
            m->at += n;
            if (m->code_n == 0) {
                m->at = 1; /* an empty code: one piece */
            }
            send_msg(m, CAM_CODE, p, 2 + n, now);
            break;
        }
        case CAMMOD_JOB_NONE:
        default:
            if (m->err_pending) {
                send_error(m, now);
                continue;
            }
            if (m->capture) {
                start_photo(m, now);
                continue;
            }
            if (m->code_pending && m->scanning) {
                m->code_pending = false;
                m->job = CAMMOD_JOB_CODE;
                m->at = 0;
                memcpy(m->sent_code, m->code, (size_t)m->code_n);
                m->sent_code_n = m->code_n;
                m->sent_code_seen = now;
                continue;
            }
            if (m->frame_again) {
                m->frame_again = false;
                start_frame(m);
                if (m->job != CAMMOD_JOB_NONE) {
                    continue;
                }
            }
            return;
        }
    }
}

static void message(cammod_t *m, uint8_t type, const uint8_t *p, int len, uint32_t now)
{
    switch (type) {
    case CAM_HELLO:
        m->waiting = false;
        if (m->job == CAMMOD_JOB_PHOTO && m->hw.photo_done) {
            m->hw.photo_done(m->hw.ctx);
        }
        m->job = CAMMOD_JOB_NONE;
        send_info(m, now);
        break;
    case CAM_ACK:
        if (len >= 1 && p[0] == m->seq) {
            m->waiting = false;
        }
        break;
    case CAM_PREVIEW:
        if (len >= 5) {
            int w = cam_get16(p), h = cam_get16(p + 2);
            bool on = p[4] == CAM_FMT_1BIT && w > 0 && h > 0;
            if (on && (w > CAMMOD_PREVIEW_MAX_W || h > CAMMOD_PREVIEW_MAX_H)) {
                set_error(m, CAM_ERR_REQUEST, "Viewfinder too big");
                break;
            }
            if (on && m->no_camera) {
                set_error(m, CAM_ERR_CAMERA, "No camera");
                break;
            }
            m->pw = on ? w : 0;
            m->ph = on ? h : 0;
            if (m->job == CAMMOD_JOB_FRAME) {
                m->job = CAMMOD_JOB_NONE; /* a frame of the old size is dropped */
            }
            if (on) {
                start_frame(m);
            }
        }
        break;
    case CAM_SCAN:
        m->scanning = len >= 1 && p[0];
        break;
    case CAM_CAPTURE:
        if (len >= 5) {
            if (m->job == CAMMOD_JOB_FRAME) {
                m->job = CAMMOD_JOB_NONE; /* the viewfinder pauses */
            }
            m->frame_again = false;
            m->capture = true;
            m->cap_w = cam_get16(p);
            m->cap_h = cam_get16(p + 2);
            m->cap_q = p[4];
        }
        break;
    default:
        if (m->hw.other) {
            m->hw.other(m->hw.ctx, type, p, len, now);
        }
        break;
    }
}

void cammod_started(cammod_t *m, uint32_t now)
{
    cammod_reset(m);
    send_info(m, now);
}

void cammod_reset(cammod_t *m)
{
    if (m->job == CAMMOD_JOB_PHOTO && m->hw.photo_done) {
        m->hw.photo_done(m->hw.ctx);
    }
    m->waiting = false;
    m->job = CAMMOD_JOB_NONE;
    m->pw = m->ph = 0;
    m->scanning = m->frame_again = m->capture = m->err_pending = false;
    m->jpg = NULL;
    cam_rx_init(&m->rx);
}

void cammod_rx(cammod_t *m, const uint8_t *data, int len, uint32_t now)
{
    for (int i = 0; i < len; i++) {
        if (cam_rx_byte(&m->rx, data[i])) {
            message(m, m->rx.type, m->rx.payload, m->rx.len, now);
        }
    }
    pump(m, now);
}

void cammod_tick(cammod_t *m, uint32_t now)
{
    if (m->waiting && now - m->sent_at >= CAM_RESEND_MS && m->last_n > 0) {
        m->sent_at = now; /* the same message again: the PDA uses a repeat once */
        m->resent++;
        m->hw.send(m->hw.ctx, m->last, m->last_n);
    }
    pump(m, now);
}

int32_t cammod_next_ms(const cammod_t *m, uint32_t now)
{
    if (m->waiting) {
        uint32_t gone = now - m->sent_at;
        return gone >= CAM_RESEND_MS ? 0 : (int32_t)(CAM_RESEND_MS - gone);
    }
    bool work = m->job != CAMMOD_JOB_NONE || m->capture || (m->code_pending && m->scanning) ||
                m->frame_again || m->err_pending;
    return work ? 0 : -1;
}

void cammod_picture_changed(cammod_t *m, uint32_t now)
{
    start_frame(m);
    pump(m, now);
}

void cammod_code(cammod_t *m, uint8_t sym, const char *text, int len, uint32_t now)
{
    if (len > CAM_CODE_MAX) {
        len = CAM_CODE_MAX;
    }
    if (m->stream && len == m->sent_code_n && !memcmp(text, m->sent_code, (size_t)len) &&
        now - m->sent_code_seen < CAMMOD_SAME_CODE_MS) {
        m->sent_code_seen = now; /* still in view: not sent again */
        return;
    }
    memcpy(m->code, text, (size_t)len);
    m->code_n = len;
    m->code_sym = sym;
    m->code_pending = true;
    pump(m, now);
}
