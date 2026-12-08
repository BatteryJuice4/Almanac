/* test_cammod.c — the camera module's own code (modules/camera/src/cammod.c), as its
 * firmware runs it, with a fake camera: INFO when it starts and on HELLO, one message
 * unanswered at a time and the same one again after 500 ms, the viewfinder's strips
 * joined back into the dithered picture, a streaming viewfinder, a photo in pieces with
 * its CRC, a failed photo, codes in pieces, the same code not resent while in view, the
 * microphone's frames passed on, bad requests and the JPEG quality scale. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cammod.h"
#include "os/crc32.h"
#include "test.h"

/* ---- A fake PDA and camera ------------------------------------------------------------- */

static cam_rx_t s_pda; /* the PDA's decoder */
static uint8_t s_msgs[64][CAM_FRAME_MAX];
static uint8_t s_type[64], s_seq[64];
static int s_len[64], s_nmsg, s_sends;
static uint8_t s_grey[120 * 90];
static bool s_have_grey = true, s_photo_ok = true;
static int s_grey_done, s_photo_done, s_other_type = -1;
static uint8_t s_jpg[2500];

static void hw_send(void *ctx, const uint8_t *frame, int len)
{
    (void)ctx;
    s_sends++;
    for (int i = 0; i < len; i++) {
        if (cam_rx_byte(&s_pda, frame[i]) && s_nmsg < 64) {
            s_type[s_nmsg] = s_pda.type;
            s_seq[s_nmsg] = s_pda.seq;
            s_len[s_nmsg] = s_pda.len;
            memcpy(s_msgs[s_nmsg], s_pda.payload, (size_t)s_pda.len);
            s_nmsg++;
        }
    }
}

static bool hw_grey(void *ctx, const uint8_t **pix, int *w, int *h)
{
    (void)ctx;
    *pix = s_grey;
    *w = 120;
    *h = 90;
    return s_have_grey;
}

static void hw_grey_done(void *ctx)
{
    (void)ctx;
    s_grey_done++;
}

static bool hw_photo(void *ctx, int w, int h, int quality, const uint8_t **jpg, uint32_t *len,
                     uint16_t *got_w, uint16_t *got_h)
{
    (void)ctx;
    (void)quality;
    if (!s_photo_ok) {
        return false;
    }
    *jpg = s_jpg;
    *len = sizeof(s_jpg);
    *got_w = (uint16_t)w;
    *got_h = (uint16_t)h;
    return true;
}

static void hw_photo_done(void *ctx)
{
    (void)ctx;
    s_photo_done++;
}

static void hw_other(void *ctx, uint8_t type, const uint8_t *p, int len, uint32_t now)
{
    (void)ctx;
    (void)p;
    (void)len;
    (void)now;
    s_other_type = type;
}

static cammod_t s_m;

static void setup(bool stream)
{
    cammod_hw_t hw = {hw_send, hw_grey, hw_grey_done, hw_photo, hw_photo_done, hw_other, NULL};
    cam_info_t in = {.version = CAM_PROTO_VERSION,
                     .sensor = "OV3660",
                     .firmware = "cam 1",
                     .max_w = 2048,
                     .max_h = 1536};
    cammod_init(&s_m, &hw, &in, stream);
    cam_rx_init(&s_pda);
    s_nmsg = s_sends = 0;
}

/* The PDA sends a message. */
static void pda(uint8_t type, const uint8_t *p, int len, uint32_t now)
{
    uint8_t f[CAM_FRAME_MAX];
    static uint8_t seq;
    int n = cam_frame(type, ++seq, p, len, f);
    cammod_rx(&s_m, f, n, now);
}

static void ack(uint32_t now)
{
    uint8_t p = s_seq[s_nmsg - 1];
    pda(CAM_ACK, &p, 1, now);
}

/* ACKs everything until the module has nothing more to send (or n messages). */
static void ack_all(uint32_t now, int most)
{
    for (int i = 0; i < most && s_m.waiting; i++) {
        ack(now);
    }
}

static void preview(int w, int h, uint32_t now)
{
    uint8_t p[5];
    cam_put16(p, (uint16_t)w);
    cam_put16(p + 2, (uint16_t)h);
    p[4] = w ? CAM_FMT_1BIT : CAM_FMT_STOP;
    pda(CAM_PREVIEW, p, 5, now);
}

/* ---- Tests -------------------------------------------------------------------------------- */

static void test_start_and_resend(void)
{
    setup(false);
    cammod_started(&s_m, 1000);
    CHECK_EQ(s_nmsg, 1);
    CHECK_EQ(s_type[0], CAM_INFO);
    cam_info_t in;
    CHECK(cam_unpack_info(s_msgs[0], s_len[0], &in));
    CHECK(!strcmp(in.sensor, "OV3660"));
    CHECK_EQ(in.max_w, 2048);

    /* nothing more until it is answered; the same message again after 500 ms */
    CHECK_EQ(cammod_next_ms(&s_m, 1100), 400);
    cammod_tick(&s_m, 1499);
    CHECK_EQ(s_sends, 1);
    cammod_tick(&s_m, 1500);
    CHECK_EQ(s_sends, 2);
    CHECK_EQ(s_nmsg, 2);
    CHECK_EQ(s_seq[1], s_seq[0]); /* the same sequence number */
    CHECK_EQ(s_m.resent, 1u);
    ack(1600);
    CHECK(!s_m.waiting);
    CHECK_EQ(cammod_next_ms(&s_m, 1600), -1);

    /* an ACK for another number does not count */
    uint8_t h = CAM_PROTO_VERSION;
    pda(CAM_HELLO, &h, 1, 2000);
    CHECK_EQ(s_type[s_nmsg - 1], CAM_INFO);
    uint8_t wrong = (uint8_t)(s_seq[s_nmsg - 1] + 1);
    pda(CAM_ACK, &wrong, 1, 2010);
    CHECK(s_m.waiting);
}

static void test_viewfinder(void)
{
    setup(false);
    for (int y = 0; y < 90; y++) {
        for (int x = 0; x < 120; x++) {
            s_grey[y * 120 + x] = (uint8_t)(x < 60 ? 0 : 255); /* black left, white right */
        }
    }
    s_grey_done = 0;
    preview(240, 180, 0);
    CHECK_EQ(s_grey_done, 1);
    /* the strips, one at a time, join into the whole picture */
    static uint8_t got[(240 / 8) * 180];
    int rows = 0, msgs = 0;
    while (rows < 180 && msgs < 40) {
        CHECK_EQ(s_type[s_nmsg - 1], CAM_FRAME);
        cam_strip_t st;
        CHECK(cam_unpack_strip(s_msgs[s_nmsg - 1], s_len[s_nmsg - 1], &st));
        CHECK_EQ(st.y, rows);
        CHECK_EQ(st.w, 240);
        CHECK_EQ(st.h, 180);
        CHECK_EQ(st.frame, 1);
        memcpy(got + st.y * 30, st.bits, (size_t)(st.rows * 30));
        rows += st.rows;
        msgs++;
        CHECK_EQ(s_nmsg, msgs); /* one unanswered at a time */
        ack(10);
    }
    CHECK_EQ(rows, 180);
    CHECK_EQ(got[0], 0xFF);  /* black on the left */
    CHECK_EQ(got[29], 0x00); /* white on the right */
    CHECK_EQ(got[179 * 30 + 14], 0xFF);
    CHECK_EQ(s_m.job, CAMMOD_JOB_NONE); /* not streaming: one frame */
    CHECK_EQ(cammod_next_ms(&s_m, 20), -1);

    /* the picture changed: a new frame */
    cammod_picture_changed(&s_m, 30);
    cam_strip_t st;
    CHECK(cam_unpack_strip(s_msgs[s_nmsg - 1], s_len[s_nmsg - 1], &st));
    CHECK_EQ(st.frame, 2);
    CHECK_EQ(st.y, 0);

    /* a new size drops the frame being sent; stop ends it */
    ack(40);
    preview(120, 90, 50);
    ack(55); /* the strip of the old size already sent is answered first */
    CHECK(cam_unpack_strip(s_msgs[s_nmsg - 1], s_len[s_nmsg - 1], &st));
    CHECK_EQ(st.w, 120);
    CHECK_EQ(st.y, 0);
    preview(0, 0, 60);
    ack_all(70, 50);
    CHECK_EQ(s_m.pw, 0);
    CHECK_EQ(s_m.job, CAMMOD_JOB_NONE);

    /* no picture: mid grey, a fine even pattern */
    s_have_grey = false;
    cammod_dither(&s_m, NULL, 0, 0, 16, 2);
    CHECK(s_m.frame[0] == 0xAA || s_m.frame[0] == 0x55);
    s_have_grey = true;

    /* too big */
    int before = s_nmsg;
    preview(401, 100, 80);
    CHECK_EQ(s_nmsg, before + 1);
    CHECK_EQ(s_type[s_nmsg - 1], CAM_ERROR);
    CHECK_EQ(s_msgs[s_nmsg - 1][0], CAM_ERR_REQUEST);
}

static void test_stream(void)
{
    setup(true);
    preview(240, 180, 0);
    int frames = 0;
    for (int i = 0; i < 200 && frames < 3; i++) {
        cam_strip_t st;
        CHECK(cam_unpack_strip(s_msgs[s_nmsg - 1], s_len[s_nmsg - 1], &st));
        if (st.y + st.rows == st.h) {
            frames++;
        }
        uint8_t seq = s_seq[s_nmsg - 1];
        s_nmsg = 0; /* only the newest message matters here */
        pda(CAM_ACK, &seq, 1, (uint32_t)i);
        CHECK_EQ(s_nmsg, 1); /* the next strip follows each ACK */
    }
    CHECK_EQ(frames, 3); /* frame after frame, paced by the ACKs */
    CHECK_EQ(s_m.frame_no, 4);
}

static void test_photo(void)
{
    setup(true);
    for (int i = 0; i < (int)sizeof(s_jpg); i++) {
        s_jpg[i] = (uint8_t)(i * 31 + 7);
    }
    preview(240, 180, 0);
    uint8_t c[5];
    cam_put16(c, 1600);
    cam_put16(c + 2, 1200);
    c[4] = 80;
    pda(CAM_CAPTURE, c, 5, 5); /* waits for the strip in flight */
    CHECK_EQ(s_type[s_nmsg - 1], CAM_FRAME);
    s_photo_done = 0;
    ack(10);
    CHECK_EQ(s_type[s_nmsg - 1], CAM_PHOTO_BEGIN);
    CHECK_EQ(cam_get32(s_msgs[s_nmsg - 1]), sizeof(s_jpg));
    CHECK_EQ(cam_get16(s_msgs[s_nmsg - 1] + 4), 1600);
    static uint8_t file[sizeof(s_jpg)];
    uint32_t got = 0;
    ack(20);
    while (s_type[s_nmsg - 1] == CAM_PHOTO_DATA) {
        uint32_t off = cam_get32(s_msgs[s_nmsg - 1]);
        int n = s_len[s_nmsg - 1] - 4;
        CHECK_EQ(off, got);
        CHECK(n <= CAM_PHOTO_CHUNK);
        memcpy(file + off, s_msgs[s_nmsg - 1] + 4, (size_t)n);
        got += (uint32_t)n;
        ack(30);
    }
    CHECK_EQ(got, sizeof(s_jpg));
    CHECK_EQ(s_type[s_nmsg - 1], CAM_PHOTO_END);
    CHECK_EQ(cam_get32(s_msgs[s_nmsg - 1]), crc32_update(0, file, (int)got));
    CHECK(!memcmp(file, s_jpg, sizeof(s_jpg)));
    ack(40);
    CHECK_EQ(s_photo_done, 1);
    CHECK_EQ(s_type[s_nmsg - 1], CAM_FRAME); /* the viewfinder goes on */

    /* a failed photo: ERROR, then the viewfinder again */
    s_photo_ok = false;
    pda(CAM_CAPTURE, c, 5, 50);
    ack(60);
    CHECK_EQ(s_type[s_nmsg - 1], CAM_ERROR);
    CHECK_EQ(s_msgs[s_nmsg - 1][0], CAM_ERR_PHOTO);
    ack(70);
    CHECK_EQ(s_type[s_nmsg - 1], CAM_FRAME);
    s_photo_ok = true;

    /* an error waits while a message is unanswered */
    pda(CAM_CAPTURE, c, 5, 72);
    s_photo_ok = false;
    preview(500, 500, 73); /* too big, while a strip is in flight */
    CHECK_EQ(s_type[s_nmsg - 1], CAM_FRAME);
    ack(74);
    CHECK_EQ(s_type[s_nmsg - 1], CAM_ERROR); /* the viewfinder's, asked for first */
    CHECK_EQ(s_msgs[s_nmsg - 1][0], CAM_ERR_REQUEST);
    ack(75);
    CHECK_EQ(s_type[s_nmsg - 1], CAM_ERROR); /* then the photo's */
    CHECK_EQ(s_msgs[s_nmsg - 1][0], CAM_ERR_PHOTO);
    ack_all(76, 40);
    s_photo_ok = true;

    /* the power going mid-photo lets the camera's buffer go */
    preview(240, 180, 77);
    pda(CAM_CAPTURE, c, 5, 80);
    ack(90);
    CHECK_EQ(s_type[s_nmsg - 1], CAM_PHOTO_BEGIN);
    s_photo_done = 0;
    cammod_reset(&s_m);
    CHECK_EQ(s_photo_done, 1);
    CHECK(!s_m.waiting);
}

static void test_codes(void)
{
    setup(true);
    static char big[2100];
    for (int i = 0; i < (int)sizeof(big); i++) {
        big[i] = (char)('a' + i % 26);
    }
    cammod_code(&s_m, CAM_SYM_QR, big, sizeof(big), 0);
    CHECK_EQ(s_nmsg, 0); /* not scanning yet: kept */
    uint8_t on = 1;
    pda(CAM_SCAN, &on, 1, 10);
    static char joined[CAM_CODE_MAX];
    int n = 0, pieces = 0;
    for (;;) {
        CHECK_EQ(s_type[s_nmsg - 1], CAM_CODE);
        CHECK_EQ(s_msgs[s_nmsg - 1][0], CAM_SYM_QR);
        int l = s_len[s_nmsg - 1] - 2;
        memcpy(joined + n, s_msgs[s_nmsg - 1] + 2, (size_t)l);
        n += l;
        pieces++;
        bool more = s_msgs[s_nmsg - 1][1] & 1;
        ack(20);
        if (!more || pieces > 5) {
            break;
        }
    }
    CHECK_EQ(pieces, 3);
    CHECK_EQ(n, (int)sizeof(big));
    CHECK(!memcmp(joined, big, sizeof(big)));

    /* the same code still in view is not sent again; once out of view for 3 s it is */
    int before = s_nmsg;
    cammod_code(&s_m, CAM_SYM_QR, big, sizeof(big), 1000);
    cammod_code(&s_m, CAM_SYM_QR, big, sizeof(big), 3900);
    CHECK_EQ(s_nmsg, before);
    cammod_code(&s_m, CAM_SYM_QR, big, sizeof(big), 7000);
    CHECK_EQ(s_nmsg, before + 1);
    ack_all(7010, 5);
    /* another code is sent at once */
    cammod_code(&s_m, CAM_SYM_QR, "WIFI:S:x;;", 10, 7020);
    CHECK_EQ(s_type[s_nmsg - 1], CAM_CODE);
    CHECK_EQ(s_len[s_nmsg - 1], 12);
    CHECK_EQ(s_msgs[s_nmsg - 1][1], 0);
    ack(7030);

    /* not streaming (the simulator): every sighting is sent */
    setup(false);
    pda(CAM_SCAN, &on, 1, 0);
    cammod_code(&s_m, CAM_SYM_QR, "A", 1, 10);
    ack(20);
    cammod_code(&s_m, CAM_SYM_QR, "A", 1, 30);
    CHECK_EQ(s_nmsg, 2);
}

static void test_no_camera(void)
{
    setup(true);
    s_m.no_camera = true;
    cammod_started(&s_m, 0);
    ack(1);
    preview(240, 180, 2);
    CHECK_EQ(s_type[s_nmsg - 1], CAM_ERROR);
    CHECK_EQ(s_msgs[s_nmsg - 1][0], CAM_ERR_CAMERA);
}

static void test_other(void)
{
    setup(false);
    uint8_t p[2] = {1, 50};
    pda(0x11, p, 2, 0); /* the audio link's RECORD */
    CHECK_EQ(s_other_type, 0x11);
    CHECK_EQ(s_nmsg, 0);

    CHECK_EQ(cammod_jpeg_q(100), 4);
    CHECK_EQ(cammod_jpeg_q(1), 63);
    CHECK_EQ(cammod_jpeg_q(0), 63);
    CHECK_EQ(cammod_jpeg_q(250), 4);
    CHECK(cammod_jpeg_q(80) > 4 && cammod_jpeg_q(80) < 20);
}

int main(void)
{
    test_start_and_resend();
    test_viewfinder();
    test_stream();
    test_photo();
    test_codes();
    test_no_camera();
    test_other();
    TEST_MAIN_END();
}
