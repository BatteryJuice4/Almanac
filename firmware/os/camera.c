/*
 * camera.c — a session with the camera module (camera.h, docs/camera.md).
 */
#include "os/camera.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/part.h"
#include "os/crc32.h"
#include "os/fs.h"

typedef struct {
    camera_listener_t fn;
    cam_rx_t rx;
    uint8_t seq;            /* ours */
    int last_seq;           /* the module's last message used (-1: none), for repeats */
    bool ready;
    cam_info_t info;
    int pw, ph;             /* viewfinder asked for */
    int fw, fh;             /* the frame in `frame` */
    int frame_cap;
    bool scanning;
    /* photo */
    bool photo;
    fs_writer_t w;
    char path[HAL_FS_PATH_MAX];
    uint32_t size, got, crc;
    char error[64];
    /* code */
    char code[CAM_CODE_MAX + 1];
    int code_n, code_len, code_sym; /* code_n: pieces so far; code_len: the last whole one */
    bool code_dropped; /* too long: the rest of it is ignored */
    uint8_t frame[];   /* the viewfinder, 1 bit per pixel */
} cam_t;

static cam_t *s;

size_t camera_mem_size(int w, int h)
{
    return sizeof(cam_t) + (size_t)((w + 7) / 8) * (size_t)h;
}

static void send(uint8_t type, const uint8_t *p, int len)
{
    uint8_t f[32];
    if (len > (int)sizeof(f) - 7)
        return;
    int n = cam_frame(type, ++s->seq, p, len, f);
    if (n > 0)
        part_uart_write(PDA_FEAT_CAMERA, f, n);
}

static void ack(uint8_t seq)
{
    send(CAM_ACK, &seq, 1);
}

void camera_open(void *mem, size_t cap, camera_listener_t fn)
{
    s = mem;
    memset(s, 0, sizeof(*s));
    s->fn = fn;
    s->last_seq = -1;
    s->frame_cap = cap > sizeof(cam_t) ? (int)(cap - sizeof(cam_t)) : 0;
    cam_rx_init(&s->rx);
    uint8_t v = CAM_PROTO_VERSION;
    send(CAM_HELLO, &v, 1);
}

static void photo_end(bool ok, const char *why)
{
    if (!s->photo)
        return;
    s->photo = false;
    if (ok && fs_writer_commit(&s->w) == 0) {
        s->fn(CAMERA_EV_PHOTO_DONE);
        return;
    }
    if (ok)
        why = "The card could not be written.";
    else
        fs_writer_abort(&s->w);
    snprintf(s->error, sizeof(s->error), "%s", why);
    s->fn(CAMERA_EV_PHOTO_FAIL);
}

void camera_close(void)
{
    if (!s)
        return;
    if (s->photo) {
        s->photo = false;
        fs_writer_abort(&s->w);
    }
    uint8_t stop[5] = {0};
    send(CAM_PREVIEW, stop, 5);
    uint8_t off = 0;
    send(CAM_SCAN, &off, 1);
    s = NULL;
}

bool camera_ready(void)
{
    return s && s->ready;
}

const cam_info_t *camera_info(void)
{
    return s ? &s->info : NULL;
}

bool camera_preview(int w, int h)
{
    if (!s)
        return false;
    if (w > 0 && (size_t)((w + 7) / 8) * (size_t)h > (size_t)s->frame_cap)
        return false;
    s->pw = w;
    s->ph = h;
    uint8_t p[5];
    cam_put16(p, (uint16_t)w);
    cam_put16(p + 2, (uint16_t)h);
    p[4] = w > 0 ? CAM_FMT_1BIT : CAM_FMT_STOP;
    send(CAM_PREVIEW, p, 5);
    return true;
}

const uint8_t *camera_frame(int *w, int *h)
{
    *w = s ? s->fw : 0;
    *h = s ? s->fh : 0;
    return s && s->fw ? s->frame : NULL;
}

void camera_scan(bool on)
{
    if (!s)
        return;
    s->scanning = on;
    s->code_n = s->code_len = 0;
    s->code[0] = '\0';
    uint8_t v = on;
    send(CAM_SCAN, &v, 1);
}

const char *camera_code(int *len, int *sym)
{
    if (len)
        *len = s ? s->code_len : 0;
    if (sym)
        *sym = s ? s->code_sym : 0;
    return s ? s->code : "";
}

bool camera_capture(const char *path, int w, int h, int quality)
{
    if (!s || !s->ready || s->photo)
        return false;
    snprintf(s->path, sizeof(s->path), "%s", path);
    if (fs_writer_open(&s->w, path) < 0) {
        snprintf(s->error, sizeof(s->error), "The card could not be written.");
        return false;
    }
    s->photo = true;
    s->size = s->got = 0;
    s->crc = 0;
    s->error[0] = '\0';
    uint8_t p[5];
    cam_put16(p, (uint16_t)w);
    cam_put16(p + 2, (uint16_t)h);
    p[4] = (uint8_t)quality;
    send(CAM_CAPTURE, p, 5);
    return true;
}

bool camera_busy(void)
{
    return s && s->photo;
}

int camera_photo_percent(void)
{
    return s && s->size ? (int)((uint64_t)s->got * 100 / s->size) : 0;
}

const char *camera_error(void)
{
    return s ? s->error : "";
}

static void strip(const uint8_t *p, int len)
{
    cam_strip_t st;
    if (!cam_unpack_strip(p, len, &st) || st.w != s->pw || st.h != s->ph)
        return; /* an old size, or damaged */
    int stride = (st.w + 7) / 8;
    if ((size_t)stride * st.h > (size_t)s->frame_cap)
        return;
    memcpy(s->frame + st.y * stride, st.bits, (size_t)(st.rows * stride));
    if (st.y + st.rows == st.h) {
        s->fw = st.w;
        s->fh = st.h;
        s->fn(CAMERA_EV_FRAME);
    }
}

static void message(uint8_t type, const uint8_t *p, int len)
{
    switch (type) {
    case CAM_INFO:
        if (cam_unpack_info(p, len, &s->info)) {
            s->ready = true;
            s->fn(CAMERA_EV_INFO);
        }
        break;
    case CAM_FRAME:
        strip(p, len);
        break;
    case CAM_PHOTO_BEGIN:
        if (s->photo && len >= 8) {
            s->size = cam_get32(p);
            s->got = 0;
            s->crc = 0;
        }
        break;
    case CAM_PHOTO_DATA:
        if (s->photo && len >= 4 && cam_get32(p) == s->got) {
            int n = len - 4;
            if (s->got + (uint32_t)n > s->size) {
                photo_end(false, "The photo came through damaged.");
                break;
            }
            fs_writer_put(&s->w, (const char *)p + 4, n);
            s->crc = crc32_update(s->crc, p + 4, n);
            s->got += (uint32_t)n;
            s->fn(CAMERA_EV_PHOTO_MORE);
        }
        break;
    case CAM_PHOTO_END:
        if (s->photo && len >= 4) {
            bool ok = s->size > 0 && s->got == s->size && cam_get32(p) == s->crc;
            photo_end(ok, "The photo came through damaged.");
        }
        break;
    case CAM_CODE:
        if (len >= 2 && s->scanning) {
            int n = len - 2;
            if (s->code_n + n > CAM_CODE_MAX) {
                s->code_dropped = true;
                n = CAM_CODE_MAX - s->code_n;
            }
            if (s->code_n == 0)
                s->code_len = 0; /* a new code starts */
            memcpy(s->code + s->code_n, p + 2, (size_t)n);
            s->code_n += n;
            s->code[s->code_n] = '\0';
            if (!(p[1] & 1)) { /* the last piece */
                s->code_sym = p[0];
                s->code_len = s->code_n;
                if (!s->code_dropped)
                    s->fn(CAMERA_EV_CODE);
                s->code_n = 0;
                s->code_dropped = false;
            }
        }
        break;
    case CAM_ERROR: {
        char msg[48] = "";
        if (len >= 2) {
            int l = p[1] < len - 2 ? p[1] : len - 2;
            l = l < (int)sizeof(msg) - 1 ? l : (int)sizeof(msg) - 1;
            memcpy(msg, p + 2, (size_t)l);
            msg[l] = '\0';
        }
        if (len >= 1 && p[0] == CAM_ERR_PHOTO) {
            photo_end(false, "The camera could not take the photo.");
        } else {
            snprintf(s->error, sizeof(s->error), "%s", msg[0] ? msg : "The camera failed.");
            s->fn(CAMERA_EV_ERROR);
        }
        break;
    }
    default: break;
    }
}

void camera_handle(const evt_t *e)
{
    if (!s || !part_news(e) || e->ctl.id != HAL_EXP_EV_UART)
        return;
    uint8_t buf[256];
    int n;
    while (s && (n = part_uart_read(PDA_FEAT_CAMERA, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n && s; i++) {
            if (!cam_rx_byte(&s->rx, buf[i]))
                continue;
            uint8_t seq = s->rx.seq;
            if (seq != s->last_seq) { /* a repeat is only acknowledged again */
                s->last_seq = seq;
                message(s->rx.type, s->rx.payload, s->rx.len);
            }
            if (s)
                ack(seq);
        }
    }
}
