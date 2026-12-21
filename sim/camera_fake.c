/*
 * camera_fake.c — a simulated camera module behind the expansion UART (docs/camera.md).
 * The link is the module firmware's own code (modules/camera/src/cammod.c): INFO on HELLO,
 * the viewfinder in dithered strips, photos in pieces with their CRC, codes, one message
 * at a time and the next only after the PDA's ACK. This file gives it a picture from a PNG
 * file instead of the camera, a JPEG file instead of the encoder and scripted codes
 * instead of the decoder; the microphone's messages go to audio_fake.c.
 *
 * It sends a viewfinder frame when one is asked for and whenever the picture changes
 * (not a steady stream, so headless tests stay deterministic). Scripts: `exp insert
 * camera`, then `camera picture NAME` (tests/ui/camera/NAME.png in the viewfinder,
 * NAME.jpg as the photo; while Scan is on, a product barcode in it is read by the module's
 * own ean.c), `camera code TEXT` (a QR code, decoded as soon as Scan is on),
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
#include "cammod.h"
#include "ean.h"
#include "hal.h"
#include "sim.h"

static cammod_t s_mod;
static bool s_on, s_fail_next;
static uint8_t *s_grey; /* the picture, grey */
static int s_pic_w, s_pic_h;
static int s_pic_gen, s_read_gen = -1; /* the picture's changes; the one last read for codes */
static uint8_t *s_jpg; /* the photo the next CAPTURE sends */
static long s_jpg_n;

static uint32_t now32(void)
{
    return (uint32_t)hal_time_ms();
}

static void hw_send(void *ctx, const uint8_t *frame, int len)
{
    (void)ctx;
    sim_link_feed(PDA_FEAT_CAMERA, frame, len);
}

static bool hw_grey(void *ctx, const uint8_t **pix, int *w, int *h)
{
    (void)ctx;
    *pix = s_grey;
    *w = s_pic_w;
    *h = s_pic_h;
    return s_grey != NULL;
}

static bool hw_photo(void *ctx, int w, int h, int quality, const uint8_t **jpg, uint32_t *len,
                     uint16_t *got_w, uint16_t *got_h)
{
    (void)ctx;
    (void)w;
    (void)h;
    (void)quality;
    if (s_fail_next || !s_jpg) {
        s_fail_next = false;
        return false;
    }
    *jpg = s_jpg;
    *len = (uint32_t)s_jpg_n;
    *got_w = 1600;
    *got_h = 1200;
    return true;
}

static void hw_other(void *ctx, uint8_t type, const uint8_t *p, int len, uint32_t now)
{
    (void)ctx;
    (void)now;
    sim_audio_frame(type, p, len); /* its microphone (audio_fake.c) */
}

static void init_once(void)
{
    static bool done;
    if (done) {
        return;
    }
    done = true;
    cammod_hw_t hw = {.send = hw_send, .grey = hw_grey, .photo = hw_photo, .other = hw_other};
    cam_info_t in = {.version = CAM_PROTO_VERSION,
                     .sensor = "OV2640 (simulated)",
                     .firmware = "cam-sim 1",
                     .max_w = 1600,
                     .max_h = 1200};
    cammod_init(&s_mod, &hw, &in, false);
}

void sim_camera_plugged(bool on)
{
    init_once();
    s_on = on;
    s_mod.code_pending = false;
    cammod_reset(&s_mod);
}

void sim_camera_power_off(void)
{
    init_once();
    cammod_reset(&s_mod);
}

void sim_camera_reboot(void)
{
    if (s_on) {
        cammod_started(&s_mod, now32());
    }
}

bool sim_camera_on(void)
{
    return s_on;
}

void sim_camera_from_pda(const uint8_t *data, int len)
{
    if (s_on) {
        cammod_rx(&s_mod, data, len, now32());
    }
}

int32_t sim_camera_due_ms(void)
{
    if (s_on && s_mod.scanning && s_grey && s_read_gen != s_pic_gen) {
        return 0; /* a picture to read for a barcode */
    }
    return s_on ? cammod_next_ms(&s_mod, now32()) : -1;
}

void sim_camera_tick(void)
{
    if (!s_on) {
        return;
    }
    /* while scanning, a new picture is read for a product barcode by the module's own
     * reader (ean.c), as the module reads its camera's frames */
    if (!s_mod.scanning) {
        s_read_gen = -1;
    } else if (s_grey && s_read_gen != s_pic_gen) {
        s_read_gen = s_pic_gen;
        char digits[14];
        int kind = ean_find(s_grey, s_pic_w, s_pic_h, s_pic_w, digits);
        if (kind != EAN_NONE) {
            cammod_code(&s_mod, kind == EAN_13 ? CAM_SYM_EAN13 : CAM_SYM_EAN8, digits, kind, now32());
        }
    }
    cammod_tick(&s_mod, now32());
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
    init_once();
    char path[512];
    snprintf(path, sizeof(path), "%s/tests/ui/camera/%s.png", sim_root_dir(), name);
    int w, h;
    uint32_t *pic = sim_png_read(path, &w, &h);
    if (!pic) {
        return false;
    }
    uint8_t *grey = malloc((size_t)w * (size_t)h);
    if (!grey) {
        free(pic);
        return false;
    }
    for (long i = 0; i < (long)w * h; i++) {
        uint32_t c = pic[i];
        grey[i] = (uint8_t)((((c >> 16) & 0xFF) * 3 + ((c >> 8) & 0xFF) * 6 + (c & 0xFF)) / 10);
    }
    free(pic);
    free(s_grey);
    s_grey = grey;
    s_pic_w = w;
    s_pic_h = h;
    s_pic_gen++;
    snprintf(path, sizeof(path), "%s/tests/ui/camera/%s.jpg", sim_root_dir(), name);
    free(s_jpg);
    s_jpg = read_file(path, &s_jpg_n);
    if (s_on) {
        cammod_picture_changed(&s_mod, now32());
    }
    return true;
}

void sim_camera_code(const char *text, int len)
{
    init_once();
    cammod_code(&s_mod, CAM_SYM_QR, text, len, now32());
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
    sim_link_feed(PDA_FEAT_CAMERA, f, n);
}
