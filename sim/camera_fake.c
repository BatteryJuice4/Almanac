/*
 * camera_fake.c — a simulated camera module behind the expansion UART (docs/camera.md),
 * speaking the link as the module's firmware will: INFO on HELLO, the viewfinder in
 * strips (dithered here as the module will), photos in pieces with their CRC, codes.
 * Like the real module it sends one message at a time and the next only after the PDA's
 * ACK.
 *
 * It sends a viewfinder frame when one is asked for and whenever the picture changes
 * (not a steady stream, so headless tests stay deterministic). Scripts: `exp insert
 * camera`, then `camera picture NAME` (tests/ui/camera/NAME.png in the viewfinder,
 * NAME.jpg as the photo), `camera code TEXT` (decoded as soon as Scan is on),
 * `camera fail` (the next photo fails), `camera garbage` (a damaged frame) and `camera
 * reboot` (the module restarts by itself: its session is lost, and it sends INFO unasked,
 * as it does whenever it starts). Turning EXP_3V3 off ends the session too; the fake starts
 * at once when powered, so it answers the HELLO that follows.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "camera_fake.h"

#include "audio_fake.h"
#include "hal.h"
#include "os/cam_proto.h"
#include "os/crc32.h"
#include "sim.h"

#ifndef PDA_SIM_ROOT_DIR
#define PDA_SIM_ROOT_DIR "."
#endif

#define PREVIEW_MAX_W 400
#define PREVIEW_MAX_H 400

typedef enum { JOB_NONE, JOB_FRAME, JOB_PHOTO, JOB_CODE } job_t;

static bool s_on, s_scanning, s_fail_next, s_waiting; /* waiting: for an ACK */
static cam_rx_t s_rx;
static uint8_t s_seq, s_last[CAM_FRAME_MAX];
static int s_last_n;
static int s_pw, s_ph;           /* viewfinder asked for (0: off) */
static uint32_t *s_pic;          /* the picture (RGB) */
static int s_pic_w, s_pic_h;
static uint8_t *s_jpg;           /* the photo the next CAPTURE sends */
static long s_jpg_n;
static char s_code[CAM_CODE_MAX + 1];
static int s_code_n;
static bool s_code_pending;
static uint16_t s_frame_no;
/* the job being sent, and what to send after it */
static job_t s_job;
static int s_at;                 /* rows sent (frame) / bytes sent (photo, code) */
static int s_photo_step;         /* 0 begin, 1 data, 2 end */
static bool s_frame_again;       /* a frame was asked for while another job ran */
static uint8_t s_frame[(PREVIEW_MAX_W / 8) * PREVIEW_MAX_H];

static void send_msg(uint8_t type, const uint8_t *p, int len)
{
    s_last_n = cam_frame(type, ++s_seq, p, len, s_last);
    if (s_last_n > 0) {
        s_waiting = true;
        sim_exp_uart_feed(s_last, s_last_n);
    }
}

/* The picture scaled to cover w x h (cropped to fit), dithered (Floyd-Steinberg) to 1 bit. */
static void make_frame(int w, int h)
{
    static int16_t err[2][PREVIEW_MAX_W + 2];
    int stride = (w + 7) / 8;
    memset(s_frame, 0, (size_t)(stride * h));
    memset(err, 0, sizeof(err));
    for (int y = 0; y < h; y++) {
        int16_t *cur = err[y & 1], *next = err[(y + 1) & 1];
        memset(next, 0, sizeof(err[0]));
        for (int x = 0; x < w; x++) {
            int g = 128; /* no picture: grey, which dithers to a fine pattern */
            if (s_pic) {
                /* scale to cover: the larger of the two ratios */
                long sx, sy;
                if ((long)s_pic_w * h > (long)s_pic_h * w) { /* wider: crop the sides */
                    long vw = (long)s_pic_h * w / h;
                    sx = (s_pic_w - vw) / 2 + (long)x * vw / w;
                    sy = (long)y * s_pic_h / h;
                } else {
                    long vh = (long)s_pic_w * h / w;
                    sx = (long)x * s_pic_w / w;
                    sy = (s_pic_h - vh) / 2 + (long)y * vh / h;
                }
                uint32_t c = s_pic[sy * s_pic_w + sx];
                g = (int)(((c >> 16) & 0xFF) * 3 + ((c >> 8) & 0xFF) * 6 + (c & 0xFF)) / 10;
            }
            int v = g + cur[x + 1] / 16;
            int out = v < 128 ? 0 : 255;
            if (!out) {
                s_frame[y * stride + x / 8] |= (uint8_t)(0x80 >> (x & 7)); /* 1 = black */
            }
            int e = v - out;
            cur[x + 2] += (int16_t)(e * 7);
            next[x] += (int16_t)(e * 3);
            next[x + 1] += (int16_t)(e * 5);
            next[x + 2] += (int16_t)e;
        }
    }
}

static void start_frame(void)
{
    if (!s_pw) {
        return;
    }
    if (s_job != JOB_NONE || s_waiting) {
        s_frame_again = true;
        return;
    }
    make_frame(s_pw, s_ph);
    s_job = JOB_FRAME;
    s_at = 0;
    s_frame_no++;
}

static void start_code(void)
{
    if (s_job != JOB_NONE || s_waiting) {
        return; /* sent when the current job ends */
    }
    s_code_pending = false;
    s_job = JOB_CODE;
    s_at = 0;
}

/* Sends the current job's next message, or starts the next job. */
static void pump(void)
{
    uint8_t p[CAM_PAYLOAD_MAX];
    while (!s_waiting) {
        switch (s_job) {
        case JOB_FRAME: {
            int rows = cam_strip_rows(s_pw);
            if (s_at >= s_ph) {
                s_job = JOB_NONE;
                continue;
            }
            if (rows > s_ph - s_at) {
                rows = s_ph - s_at;
            }
            int stride = (s_pw + 7) / 8;
            cam_strip_t st = {s_frame_no, (uint16_t)s_at, (uint16_t)rows, (uint16_t)s_pw,
                              (uint16_t)s_ph, s_frame + s_at * stride};
            s_at += rows;
            send_msg(CAM_FRAME, p, cam_pack_strip(&st, p));
            break;
        }
        case JOB_PHOTO:
            if (s_photo_step == 0) {
                cam_put32(p, (uint32_t)s_jpg_n);
                cam_put16(p + 4, 1600);
                cam_put16(p + 6, 1200);
                s_photo_step = 1;
                s_at = 0;
                send_msg(CAM_PHOTO_BEGIN, p, 8);
            } else if (s_photo_step == 1 && s_at < s_jpg_n) {
                int n = s_jpg_n - s_at < CAM_PHOTO_CHUNK ? (int)(s_jpg_n - s_at) : CAM_PHOTO_CHUNK;
                cam_put32(p, (uint32_t)s_at);
                memcpy(p + 4, s_jpg + s_at, (size_t)n);
                s_at += n;
                send_msg(CAM_PHOTO_DATA, p, 4 + n);
            } else if (s_photo_step == 1) {
                cam_put32(p, crc32_update(0, s_jpg, (int)s_jpg_n));
                s_photo_step = 2;
                send_msg(CAM_PHOTO_END, p, 4);
            } else {
                s_job = JOB_NONE;
                s_frame_again = s_pw > 0; /* the viewfinder goes on */
            }
            break;
        case JOB_CODE: {
            if (s_at >= s_code_n && s_code_n > 0) {
                s_job = JOB_NONE;
                continue;
            }
            int n = s_code_n - s_at < CAM_PAYLOAD_MAX - 2 ? s_code_n - s_at : CAM_PAYLOAD_MAX - 2;
            p[0] = CAM_SYM_QR;
            p[1] = s_at + n < s_code_n ? 1 : 0;
            memcpy(p + 2, s_code + s_at, (size_t)n);
            s_at += n;
            if (s_code_n == 0) {
                s_at = 1; /* an empty code: one piece */
            }
            send_msg(CAM_CODE, p, 2 + n);
            break;
        }
        case JOB_NONE:
        default:
            if (s_code_pending && s_scanning) {
                start_code();
                continue;
            }
            if (s_frame_again) {
                s_frame_again = false;
                start_frame();
                if (s_job != JOB_NONE) {
                    continue;
                }
            }
            return;
        }
    }
}

static void send_info(void)
{
    uint8_t p[64];
    cam_info_t in = {.version = CAM_PROTO_VERSION, .sensor = "OV2640 (simulated)",
                     .firmware = "cam-sim 1", .max_w = 1600, .max_h = 1200};
    send_msg(CAM_INFO, p, cam_pack_info(&in, p));
}

static void error(uint8_t code, const char *msg)
{
    uint8_t p[64];
    int l = (int)strlen(msg);
    p[0] = code;
    p[1] = (uint8_t)l;
    memcpy(p + 2, msg, (size_t)l);
    send_msg(CAM_ERROR, p, 2 + l);
}

static void message(uint8_t type, const uint8_t *p, int len)
{
    switch (type) {
    case CAM_HELLO:
        s_waiting = false;
        s_job = JOB_NONE;
        send_info();
        break;
    case CAM_ACK:
        if (len >= 1 && p[0] == s_seq) {
            s_waiting = false;
        }
        break;
    case CAM_PREVIEW:
        if (len >= 5) {
            int w = cam_get16(p), h = cam_get16(p + 2);
            bool on = p[4] == CAM_FMT_1BIT && w > 0 && h > 0;
            if (on && (w > PREVIEW_MAX_W || h > PREVIEW_MAX_H)) {
                if (!s_waiting) {
                    error(CAM_ERR_REQUEST, "Viewfinder too big");
                }
                break;
            }
            s_pw = on ? w : 0;
            s_ph = on ? h : 0;
            if (s_job == JOB_FRAME) {
                s_job = JOB_NONE; /* a frame of the old size is dropped */
            }
            if (on) {
                start_frame();
            }
        }
        break;
    case CAM_SCAN:
        s_scanning = len >= 1 && p[0];
        break;
    case CAM_CAPTURE:
        if (s_job == JOB_FRAME) {
            s_job = JOB_NONE; /* the viewfinder pauses */
        }
        if (s_fail_next || !s_jpg) {
            s_fail_next = false;
            if (!s_waiting) {
                error(CAM_ERR_PHOTO, "Capture failed");
            }
            break;
        }
        s_job = JOB_PHOTO;
        s_photo_step = 0;
        break;
    default:
        sim_audio_frame(type, p, len); /* its microphone (audio_fake.c) */
        break;
    }
}

/* The module's session state, as after a start (the picture and a code waiting in
 * front of the camera stay). */
static void reset_session(void)
{
    s_waiting = false;
    s_job = JOB_NONE;
    s_pw = s_ph = 0;
    s_scanning = s_frame_again = false;
    cam_rx_init(&s_rx);
}

void sim_camera_plugged(bool on)
{
    s_on = on;
    s_code_pending = false;
    reset_session();
}

void sim_camera_power_off(void)
{
    reset_session();
}

void sim_camera_reboot(void)
{
    if (s_on) {
        reset_session();
        send_info();
    }
}

bool sim_camera_on(void)
{
    return s_on;
}

void sim_camera_from_pda(const uint8_t *data, int len)
{
    if (!s_on) {
        return;
    }
    for (int i = 0; i < len; i++) {
        if (cam_rx_byte(&s_rx, data[i])) {
            message(s_rx.type, s_rx.payload, s_rx.len);
        }
    }
    pump();
}

static void *read_file(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *b = *n > 0 ? malloc((size_t)*n) : NULL;
    if (b && fread(b, 1, (size_t)*n, f) != (size_t)*n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    return b;
}

bool sim_camera_picture(const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/tests/ui/camera/%s.png", PDA_SIM_ROOT_DIR, name);
    int w, h;
    uint32_t *pic = sim_png_read(path, &w, &h);
    if (!pic) {
        return false;
    }
    free(s_pic);
    s_pic = pic;
    s_pic_w = w;
    s_pic_h = h;
    snprintf(path, sizeof(path), "%s/tests/ui/camera/%s.jpg", PDA_SIM_ROOT_DIR, name);
    free(s_jpg);
    s_jpg = read_file(path, &s_jpg_n);
    if (s_on) {
        start_frame();
        pump();
    }
    return true;
}

void sim_camera_code(const char *text, int len)
{
    if (len > CAM_CODE_MAX) {
        len = CAM_CODE_MAX;
    }
    memcpy(s_code, text, (size_t)len);
    s_code_n = len;
    s_code_pending = true;
    if (s_on) {
        pump();
    }
}

void sim_camera_fail_next(void)
{
    s_fail_next = true;
}

void sim_camera_garbage(void)
{
    /* a frame with a wrong CRC, as from a bad contact: the PDA drops it */
    uint8_t f[CAM_FRAME_MAX], p[16] = {0};
    int n = cam_frame(CAM_FRAME, 0x55, p, 16, f);
    f[n - 1] ^= 0xFF;
    sim_exp_uart_feed(f, n);
}
