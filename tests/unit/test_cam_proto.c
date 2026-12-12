/* test_cam_proto.c — the camera module's link (os/cam_proto.c, docs/camera.md) and a
 * session against a scripted module (os/camera.c): HELLO/INFO, a viewfinder frame in
 * strips, a photo into its file (and a damaged one leaving no file), repeats, codes in
 * pieces, and damaged frames. */
#include <string.h>

#include "hal.h"
#include "os/cam_proto.h"
#include "os/camera.h"
#include "os/crc32.h"
#include "os/fs.h"
#include "os/part.h"
#include "test.h"
#include "test_data.h"

int fake_exp_uart_feed(const uint8_t *data, int len);
int fake_exp_uart_sent(uint8_t *buf, int cap);

static uint8_t s_mseq;
static camera_ev_t s_ev[16];
static int s_ev_n;

static void listener(camera_ev_t ev)
{
    if (s_ev_n < 16)
        s_ev[s_ev_n++] = ev;
}

static bool saw(camera_ev_t ev)
{
    for (int i = 0; i < s_ev_n; i++)
        if (s_ev[i] == ev)
            return true;
    return false;
}

static void pump(void)
{
    evt_t e = {.type = EVT_EXP};
    e.ctl.id = HAL_EXP_EV_UART;
    camera_handle(&e);
}

/* The module sends one message (with seq, or the next one) and the PDA reads it. */
static void mod_send_seq(uint8_t type, uint8_t seq, const uint8_t *p, int len)
{
    uint8_t f[CAM_FRAME_MAX];
    int n = cam_frame(type, seq, p, len, f);
    CHECK(n > 0);
    fake_exp_uart_feed(f, n);
    pump();
}

static void mod_send(uint8_t type, const uint8_t *p, int len)
{
    mod_send_seq(type, ++s_mseq, p, len);
}

/* The PDA's messages since the last call, decoded; returns how many (types in out). */
static int pda_sent(uint8_t *types, uint8_t *last_payload, int max)
{
    static uint8_t buf[8192];
    int n = fake_exp_uart_sent(buf, sizeof(buf)), k = 0;
    cam_rx_t rx;
    cam_rx_init(&rx);
    for (int i = 0; i < n; i++) {
        if (cam_rx_byte(&rx, buf[i]) && k < max) {
            types[k++] = rx.type;
            if (last_payload)
                memcpy(last_payload, rx.payload, (size_t)rx.len);
        }
    }
    return k;
}

static void test_frames(void)
{
    uint8_t f[CAM_FRAME_MAX], p[CAM_PAYLOAD_MAX];
    memset(p, 0x5A, sizeof(p));
    p[0] = CAM_SYNC; /* a sync byte inside the payload */
    int n = cam_frame(CAM_PHOTO_DATA, 7, p, CAM_PAYLOAD_MAX, f);
    CHECK_EQ(n, CAM_FRAME_MAX);
    CHECK_EQ(cam_frame(CAM_PHOTO_DATA, 7, p, CAM_PAYLOAD_MAX + 1, f), -1);
    cam_rx_t rx;
    cam_rx_init(&rx);
    int got = 0;
    uint8_t noise[] = {0x00, CAM_SYNC, 0xFF, 0xFF}; /* a false start (too long) */
    for (int i = 0; i < 4; i++)
        got += cam_rx_byte(&rx, noise[i]);
    for (int i = 0; i < n; i++)
        got += cam_rx_byte(&rx, f[i]);
    CHECK(got == 1 && rx.type == CAM_PHOTO_DATA && rx.seq == 7 && rx.len == CAM_PAYLOAD_MAX &&
          !memcmp(rx.payload, p, CAM_PAYLOAD_MAX));
    f[100] ^= 1; /* damaged: dropped */
    got = 0;
    for (int i = 0; i < n; i++)
        got += cam_rx_byte(&rx, f[i]);
    CHECK(got == 0 && rx.bad >= 1);

    cam_info_t in = {.version = 1, .sensor = "OV2640", .firmware = "cam-0.1", .max_w = 1600,
                     .max_h = 1200},
               out;
    n = cam_pack_info(&in, p);
    CHECK(cam_unpack_info(p, n, &out) && !strcmp(out.sensor, "OV2640") &&
          !strcmp(out.firmware, "cam-0.1") && out.max_w == 1600 && out.max_h == 1200);
    CHECK(!cam_unpack_info(p, n - 1, &out));
    p[1] = 200; /* a string longer than the payload */
    CHECK(!cam_unpack_info(p, n, &out));

    CHECK_EQ(cam_strip_rows(240), 33); /* 990 / 30 */
    uint8_t bits[30 * 33];
    cam_strip_t s = {.frame = 3, .y = 0, .rows = 33, .w = 240, .h = 180, .bits = bits}, t;
    n = cam_pack_strip(&s, p);
    CHECK(n == CAM_FRAME_HDR + 990 && cam_unpack_strip(p, n, &t) && t.rows == 33 && t.h == 180);
    CHECK(!cam_unpack_strip(p, n - 1, &t));
    s.y = 160; /* past the end */
    n = cam_pack_strip(&s, p);
    CHECK(!cam_unpack_strip(p, n, &t));
    s.rows = 34;
    CHECK_EQ(cam_pack_strip(&s, p), -1);
}

static void test_session(void)
{
    static uint8_t mem[64 * 1024];
    CHECK(camera_mem_size(240, 180) <= sizeof(mem));
    uint8_t types[64], last[CAM_PAYLOAD_MAX], p[CAM_PAYLOAD_MAX];
    camera_open(mem, sizeof(mem), listener);
    CHECK(pda_sent(types, last, 64) == 1 && types[0] == CAM_HELLO && last[0] == 1);
    CHECK(!camera_ready());
    CHECK(!camera_capture("/sd/PDA/photos/x.jpg", 640, 480, 80)); /* not ready yet */

    cam_info_t in = {.version = 1, .sensor = "OV2640", .firmware = "t", .max_w = 1600,
                     .max_h = 1200};
    mod_send(CAM_INFO, p, cam_pack_info(&in, p));
    CHECK(camera_ready() && saw(CAMERA_EV_INFO) && !strcmp(camera_info()->sensor, "OV2640"));
    CHECK(pda_sent(types, last, 64) == 1 && types[0] == CAM_ACK && last[0] == s_mseq);

    /* viewfinder: a 240 x 180 frame in strips; drawn once all have arrived */
    CHECK(!camera_preview(4000, 4000)); /* bigger than the memory */
    CHECK(camera_preview(240, 180));
    CHECK(pda_sent(types, last, 64) == 1 && types[0] == CAM_PREVIEW && last[4] == CAM_FMT_1BIT);
    static uint8_t img[30 * 180];
    for (int i = 0; i < (int)sizeof(img); i++)
        img[i] = (uint8_t)(i * 7);
    s_ev_n = 0;
    int rows = cam_strip_rows(240);
    for (int y = 0; y < 180; y += rows) {
        CHECK(!saw(CAMERA_EV_FRAME));
        cam_strip_t s = {.frame = 1, .y = (uint16_t)y,
                         .rows = (uint16_t)(y + rows > 180 ? 180 - y : rows), .w = 240, .h = 180,
                         .bits = img + y * 30};
        mod_send(CAM_FRAME, p, cam_pack_strip(&s, p));
    }
    int w, h;
    const uint8_t *fr = camera_frame(&w, &h);
    CHECK(saw(CAMERA_EV_FRAME) && fr && w == 240 && h == 180 && !memcmp(fr, img, sizeof(img)));
    CHECK_EQ(pda_sent(types, NULL, 64), 6); /* one ACK each */

    /* a repeat (same seq) is acknowledged but not used twice */
    s_ev_n = 0;
    cam_strip_t s = {.frame = 2, .y = 165, .rows = 15, .w = 240, .h = 180, .bits = img};
    mod_send(CAM_FRAME, p, cam_pack_strip(&s, p));
    CHECK(saw(CAMERA_EV_FRAME));
    s_ev_n = 0;
    mod_send_seq(CAM_FRAME, s_mseq, p, cam_pack_strip(&s, p));
    CHECK(!saw(CAMERA_EV_FRAME));
    CHECK(pda_sent(types, last, 64) == 2 && types[1] == CAM_ACK && last[0] == s_mseq);

    /* a photo, in pieces, into its file */
    fs_mkdirs("/sd/PDA/photos");
    static uint8_t jpg[2500];
    for (int i = 0; i < (int)sizeof(jpg); i++)
        jpg[i] = (uint8_t)(i ^ (i >> 3));
    const char *path = "/sd/PDA/photos/2026-12-05_101500.jpg";
    CHECK(camera_capture(path, 1600, 1200, 85) && camera_busy());
    CHECK(!camera_capture(path, 1600, 1200, 85)); /* one at a time */
    CHECK(pda_sent(types, last, 64) == 1 && types[0] == CAM_CAPTURE && last[4] == 85);
    cam_put32(p, sizeof(jpg));
    cam_put16(p + 4, 1600);
    cam_put16(p + 6, 1200);
    mod_send(CAM_PHOTO_BEGIN, p, 8);
    for (uint32_t off = 0; off < sizeof(jpg); off += CAM_PHOTO_CHUNK) {
        int n = sizeof(jpg) - off < CAM_PHOTO_CHUNK ? (int)(sizeof(jpg) - off) : CAM_PHOTO_CHUNK;
        cam_put32(p, off);
        memcpy(p + 4, jpg + off, (size_t)n);
        mod_send(CAM_PHOTO_DATA, p, 4 + n);
    }
    CHECK(camera_photo_percent() == 100 && !fs_exists(path)); /* not until PHOTO_END */
    s_ev_n = 0;
    cam_put32(p, crc32_update(0, jpg, sizeof(jpg)));
    mod_send(CAM_PHOTO_END, p, 4);
    CHECK(saw(CAMERA_EV_PHOTO_DONE) && !camera_busy());
    static char back[4096];
    CHECK_EQ(fs_read_file(path, back, sizeof(back)), (int)sizeof(jpg));
    CHECK(!memcmp(back, jpg, sizeof(jpg)));

    /* a wrong CRC: no file */
    const char *bad = "/sd/PDA/photos/bad.jpg";
    CHECK(camera_capture(bad, 640, 480, 80));
    cam_put32(p, 100);
    mod_send(CAM_PHOTO_BEGIN, p, 8);
    cam_put32(p, 0);
    memset(p + 4, 1, 100);
    mod_send(CAM_PHOTO_DATA, p, 104);
    s_ev_n = 0;
    cam_put32(p, 12345);
    mod_send(CAM_PHOTO_END, p, 4);
    CHECK(saw(CAMERA_EV_PHOTO_FAIL) && !fs_exists(bad) && strstr(camera_error(), "damaged"));

    /* the camera fails: no file either */
    CHECK(camera_capture(bad, 640, 480, 80));
    s_ev_n = 0;
    p[0] = CAM_ERR_PHOTO;
    p[1] = 0;
    mod_send(CAM_ERROR, p, 2);
    CHECK(saw(CAMERA_EV_PHOTO_FAIL) && !fs_exists(bad) && !camera_busy());

    /* a code in two pieces, only while scanning */
    s_ev_n = 0;
    p[0] = CAM_SYM_QR;
    p[1] = 0;
    memcpy(p + 2, "ignored", 7);
    mod_send(CAM_CODE, p, 9);
    CHECK(!saw(CAMERA_EV_CODE));
    camera_scan(true);
    p[1] = 1;
    memcpy(p + 2, "WIFI:S:Home", 11);
    mod_send(CAM_CODE, p, 13);
    CHECK(!saw(CAMERA_EV_CODE));
    p[1] = 0;
    memcpy(p + 2, "Net;;", 5);
    mod_send(CAM_CODE, p, 7);
    int len, sym;
    const char *code = camera_code(&len, &sym);
    CHECK(saw(CAMERA_EV_CODE) && sym == CAM_SYM_QR && !strcmp(code, "WIFI:S:HomeNet;;") &&
          len == 16);

    /* an error message */
    s_ev_n = 0;
    p[0] = CAM_ERR_CAMERA;
    p[1] = 9;
    memcpy(p + 2, "No sensor", 9);
    mod_send(CAM_ERROR, p, 11);
    CHECK(saw(CAMERA_EV_ERROR) && !strcmp(camera_error(), "No sensor"));

    /* closing drops a photo in progress and stops the viewfinder and scanning */
    CHECK(camera_capture(bad, 640, 480, 80));
    pda_sent(types, NULL, 64);
    camera_close();
    CHECK(!fs_exists(bad) && !camera_ready());
    int k = pda_sent(types, last, 64);
    CHECK(k == 2 && types[0] == CAM_PREVIEW && types[1] == CAM_SCAN && last[0] == 0);
    pump(); /* nothing happens after closing */
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    static const exp_module_t mod = {.vendor = EXP_VENDOR_PICO_PDA, .product = EXP_PRODUCT_CAMERA};
    part_module_in(&mod); /* the services talk to the module that is in */
    test_frames();
    test_session();
    TEST_MAIN_END();
}
