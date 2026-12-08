/*
 * cammod.h — the camera link's module side (docs/camera.md), with no chip code: it answers
 * the PDA's frames, shrinks and dithers the camera's grey picture into the viewfinder's
 * strips, streams a photo in pieces with its CRC, and sends decoded codes. It keeps to the
 * link's rule: one message unanswered at a time, sent again after 500 ms without an ACK.
 *
 * The camera module's firmware (modules/camera/esp32s3/) gives it the camera and the QR
 * decoder; the simulator's camera module (sim/camera_fake.c) gives it pictures from PNG
 * files and scripted codes. Frames that are not the camera's (the microphone's,
 * docs/audio.md) go to hw.other. No allocation.
 */
#ifndef PDA_CAMMOD_H
#define PDA_CAMMOD_H

#include <stdbool.h>
#include <stdint.h>

#include "os/cam_proto.h"

#define CAMMOD_PREVIEW_MAX_W 400
#define CAMMOD_PREVIEW_MAX_H 400
#define CAMMOD_SAME_CODE_MS  3000 /* the same code seen again within this is not resent */

typedef struct {
    void (*send)(void *ctx, const uint8_t *frame, int len); /* to the PDA's UART */
    /* The scene as a grey picture, 8 bits a pixel, any size (the camera's own). False if
     * there is none (the viewfinder then shows mid grey). The picture stays valid until
     * grey_done(). */
    bool (*grey)(void *ctx, const uint8_t **pix, int *w, int *h);
    void (*grey_done)(void *ctx);
    /* Takes a photo about w x h (the camera's nearest size) at JPEG quality 1..100. False
     * if it failed. The file stays valid until photo_done(). */
    bool (*photo)(void *ctx, int w, int h, int quality, const uint8_t **jpg, uint32_t *len,
                  uint16_t *got_w, uint16_t *got_h);
    void (*photo_done)(void *ctx);
    /* A frame of another link on the same wire (the microphone's: audmod_frame), or NULL. */
    void (*other)(void *ctx, uint8_t type, const uint8_t *p, int len, uint32_t now);
    void *ctx;
} cammod_hw_t;

typedef enum { CAMMOD_JOB_NONE, CAMMOD_JOB_FRAME, CAMMOD_JOB_PHOTO, CAMMOD_JOB_CODE } cammod_job_t;

typedef struct {
    cammod_hw_t hw;
    cam_info_t info;
    bool no_camera; /* the camera did not start: a viewfinder or photo asked for gets ERROR */
    /* stream: the viewfinder runs on by itself and a code seen again within
     * CAMMOD_SAME_CODE_MS is not resent (the module, whose decoder sees the same code in
     * every frame). false: a frame only when asked or on cammod_picture_changed(), and every
     * code is sent (the simulator, whose scripts show each code once). */
    bool stream;
    cam_rx_t rx;
    /* Sending */
    uint8_t seq;
    bool waiting; /* for the ACK of last[] */
    uint8_t last[CAM_FRAME_MAX];
    int last_n;
    uint32_t sent_at;
    unsigned resent;
    /* What the PDA asked for */
    int pw, ph; /* viewfinder size (0: off) */
    bool scanning;
    bool capture; /* a CAPTURE waits to be taken */
    int cap_w, cap_h, cap_q;
    /* The job being sent */
    cammod_job_t job;
    int at;         /* rows sent (frame) / bytes sent (photo, code) */
    int photo_step; /* 0 begin, 1 data, 2 end */
    bool frame_again;
    uint16_t frame_no;
    const uint8_t *jpg;
    uint32_t jpg_n;
    uint16_t jpg_w, jpg_h;
    /* Codes */
    char code[CAM_CODE_MAX];
    int code_n;
    uint8_t code_sym;
    bool code_pending;
    char sent_code[CAM_CODE_MAX];
    int sent_code_n;
    uint32_t sent_code_seen; /* when it was last seen */
    /* An ERROR waiting for its turn */
    bool err_pending;
    uint8_t err_code;
    char err_msg[48];
    uint8_t frame[(CAMMOD_PREVIEW_MAX_W / 8) * CAMMOD_PREVIEW_MAX_H];
    int16_t err[2][CAMMOD_PREVIEW_MAX_W + 2];
} cammod_t;

void cammod_init(cammod_t *m, const cammod_hw_t *hw, const cam_info_t *info, bool stream);
/* The module has started (power on, a reset): sends INFO unasked, as the link asks. */
void cammod_started(cammod_t *m, uint32_t now);
/* The power went or the module restarts: the session is forgotten. */
void cammod_reset(cammod_t *m);
/* Bytes from the PDA. */
void cammod_rx(cammod_t *m, const uint8_t *data, int len, uint32_t now);
/* Sends what can be sent and resends what was not answered. */
void cammod_tick(cammod_t *m, uint32_t now);
/* Milliseconds until cammod_tick() has work, or -1. */
int32_t cammod_next_ms(const cammod_t *m, uint32_t now);
/* The picture changed (stream off): a new viewfinder frame. */
void cammod_picture_changed(cammod_t *m, uint32_t now);
/* A code was decoded (the module's decoder, or a script): sent once scanning is on. With
 * stream on, the code sent last is not sent again while it stays in view (seen again
 * within CAMMOD_SAME_CODE_MS of the last sighting). */
void cammod_code(cammod_t *m, uint8_t sym, const char *text, int len, uint32_t now);
/* Sends an ERROR (CAM_ERR_*) as soon as no message is unanswered. */
void cammod_error(cammod_t *m, uint8_t code, const char *msg, uint32_t now);

/* Pure parts (tests): the grey picture scaled to cover w x h, cropped to fit, dithered
 * (Floyd-Steinberg) to 1 bit, 1 = black, rows padded to bytes. pix NULL: mid grey. */
void cammod_dither(cammod_t *m, const uint8_t *pix, int pw, int ph, int w, int h);
/* JPEG quality 1..100 as the camera driver's 0..63 (lower is better). */
int cammod_jpeg_q(int quality);

#endif
