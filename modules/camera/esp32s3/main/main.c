/*
 * main.c — the camera module's firmware on a Seeed XIAO ESP32S3 Sense (docs/camera.md):
 * the PDA's UART, the camera (OV2640 or OV3660, Espressif's esp32-camera driver), QR codes
 * decoded on the module (quirc), and the board's PDM microphone for the audio link
 * (docs/audio.md, record only). What the module says is modules/camera/src/cammod.c and
 * modules/audio/src/audmod.c, the same code the simulator runs; this file gives them the
 * chip. UNTESTED ON HARDWARE (compiles with ESP-IDF 5.5.6): see ../README.md.
 *
 * Two tasks:
 *   link (core 0)    the UART, cammod and audmod; the only task that sends to the PDA
 *   camera (core 1)  takes grey VGA frames while the viewfinder or Scan is on, keeps the
 *                    newest for the viewfinder and runs quirc (QR codes), then ean.c (product
 *                    barcodes), on it while scanning
 * A photo stops the camera task, starts the camera again in JPEG mode at the size asked
 * for, takes one frame (after a few for the exposure to settle), and goes back to grey
 * once the file has gone to the PDA.
 *
 * Pins (XIAO ESP32S3 labels / GPIO):
 *   D6 / GPIO43  UART TX to the PDA      D7 / GPIO44  UART RX from the PDA
 *   camera (on the Sense board): XCLK 10, SIOD 40, SIOC 39, D7..D0 48 11 12 14 16 18 17 15,
 *                                VSYNC 38, HREF 47, PCLK 13; no PWDN or RESET pin
 *   microphone (on the Sense board): PDM clock GPIO42, data GPIO41
 * (Seeed's pin list for the Sense board: check against the board in hand.)
 */
#include <stdio.h>
#include <string.h>

#include "audmod.h"
#include "cammod.h"
#include "driver/i2s_pdm.h"
#include "driver/uart.h"
#include "esp_camera.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "quirc.h"
#include "ean.h"

#define TAG "camera"

#define PIN_TX      43
#define PIN_RX      44
#define PIN_PDM_CLK 42
#define PIN_PDM_DIN 41

#define PDA_UART   UART_NUM_1
#define PDA_BAUD   2000000 /* the module's ID EEPROM says the same (docs/camera.md) */
#define FW_VERSION "esp32s3 0.1"

#define GREY_SIZE FRAMESIZE_VGA /* viewfinder and Scan: 640 x 480, 300 KB in PSRAM */
#define GREY_W    640
#define GREY_H    480
#define SETTLE    3 /* frames dropped after a mode change, for the exposure */

static cammod_t s_cam;
static audmod_t s_aud;
static TaskHandle_t s_cam_task;

/* Camera state, shared by the two tasks */
static SemaphoreHandle_t s_cam_lock;  /* the camera driver: held by the camera task per
                                         frame, and by the link task through a photo */
static SemaphoreHandle_t s_grey_lock; /* s_grey while the link task dithers it */
static SemaphoreHandle_t s_new_grey;  /* given when s_grey holds a newer frame */
static uint8_t *s_grey;               /* the newest grey frame (PSRAM) */
static bool s_grey_ok, s_camera_ok;
static volatile bool s_want_view, s_want_scan;
static camera_fb_t *s_photo_fb;
static uint16_t s_max_w, s_max_h;

/* A decoded code waiting for the link task */
static SemaphoreHandle_t s_code_lock;
static bool s_code_ready;
static char s_code_text[CAM_CODE_MAX];
static int s_code_len;
static uint8_t s_code_sym; /* CAM_SYM_QR, _EAN13 or _EAN8 */

/* The microphone */
static i2s_chan_handle_t s_mic;
static bool s_mic_on;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

/* ---- The camera --------------------------------------------------------------------------- */

static bool camera_start(pixformat_t format, framesize_t size, int jpeg_q)
{
    camera_config_t c = {
        .pin_pwdn = -1,
        .pin_reset = -1,
        .pin_xclk = 10,
        .pin_sccb_sda = 40,
        .pin_sccb_scl = 39,
        .pin_d7 = 48,
        .pin_d6 = 11,
        .pin_d5 = 12,
        .pin_d4 = 14,
        .pin_d3 = 16,
        .pin_d2 = 18,
        .pin_d1 = 17,
        .pin_d0 = 15,
        .pin_vsync = 38,
        .pin_href = 47,
        .pin_pclk = 13,
        .xclk_freq_hz = 20000000,
        .ledc_timer = LEDC_TIMER_0,
        .ledc_channel = LEDC_CHANNEL_0,
        .pixel_format = format,
        .frame_size = size,
        .jpeg_quality = jpeg_q,
        .fb_count = format == PIXFORMAT_JPEG ? 1 : 2,
        .fb_location = CAMERA_FB_IN_PSRAM,
        .grab_mode = format == PIXFORMAT_JPEG ? CAMERA_GRAB_WHEN_EMPTY : CAMERA_GRAB_LATEST,
    };
    esp_err_t e = esp_camera_init(&c);
    if (e != ESP_OK) {
        ESP_LOGW(TAG, "camera init (format %d, size %d): %s", format, size, esp_err_to_name(e));
        return false;
    }
    return true;
}

/* The sensor's name and largest photo, for INFO. */
static void camera_identify(cam_info_t *in)
{
    sensor_t *s = esp_camera_sensor_get();
    camera_sensor_info_t *si = s ? esp_camera_sensor_get_info(&s->id) : NULL;
    if (si) {
        snprintf(in->sensor, sizeof(in->sensor), "%s", si->name);
        s_max_w = resolution[si->max_size].width;
        s_max_h = resolution[si->max_size].height;
    } else {
        snprintf(in->sensor, sizeof(in->sensor), "%s", s ? "unknown" : "none");
        s_max_w = 1600;
        s_max_h = 1200;
    }
    in->max_w = s_max_w;
    in->max_h = s_max_h;
}

/* The 4:3 size nearest to w x h without going over it (or the sensor's largest). */
static framesize_t photo_size(int w, uint16_t *got_w, uint16_t *got_h)
{
    static const framesize_t sizes[] = {FRAMESIZE_QXGA, FRAMESIZE_UXGA, FRAMESIZE_XGA,
                                        FRAMESIZE_SVGA, FRAMESIZE_VGA};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        int sw = resolution[sizes[i]].width;
        if (sw <= w && sw <= s_max_w) {
            *got_w = (uint16_t)sw;
            *got_h = resolution[sizes[i]].height;
            return sizes[i];
        }
    }
    *got_w = 640;
    *got_h = 480;
    return FRAMESIZE_VGA;
}

static void drop_frames(int n)
{
    for (int i = 0; i < n; i++) {
        camera_fb_t *fb = esp_camera_fb_get();
        if (fb) {
            esp_camera_fb_return(fb);
        }
    }
}

static void decode(struct quirc *q, const uint8_t *pix)
{
    static struct quirc_code code; /* ~4 KB and ~9 KB: not on the task's stack */
    static struct quirc_data data;
    int w, h;
    uint8_t *img = quirc_begin(q, &w, &h);
    memcpy(img, pix, (size_t)w * (size_t)h);
    quirc_end(q);
    int n = quirc_count(q);
    for (int i = 0; i < n; i++) {
        quirc_extract(q, i, &code);
        quirc_decode_error_t err = quirc_decode(&code, &data);
        if (err == QUIRC_ERROR_DATA_ECC) {
            quirc_flip(&code); /* a mirrored code (seen through glass, or printed so) */
            err = quirc_decode(&code, &data);
        }
        if (err != QUIRC_SUCCESS) {
            continue;
        }
        xSemaphoreTake(s_code_lock, portMAX_DELAY);
        if (!s_code_ready) {
            s_code_len = data.payload_len < CAM_CODE_MAX ? data.payload_len : CAM_CODE_MAX;
            memcpy(s_code_text, data.payload, (size_t)s_code_len);
            s_code_sym = CAM_SYM_QR;
            s_code_ready = true;
        }
        xSemaphoreGive(s_code_lock);
        return; /* one code a frame */
    }
    /* no QR code: a product barcode (EAN-13, UPC-A, EAN-8; ean.c) */
    char digits[14];
    int kind = ean_find(pix, w, h, w, digits);
    if (kind != EAN_NONE) {
        xSemaphoreTake(s_code_lock, portMAX_DELAY);
        if (!s_code_ready) {
            s_code_len = kind;
            memcpy(s_code_text, digits, (size_t)kind);
            s_code_sym = kind == EAN_13 ? CAM_SYM_EAN13 : CAM_SYM_EAN8;
            s_code_ready = true;
        }
        xSemaphoreGive(s_code_lock);
    }
}

static void camera_task(void *arg)
{
    (void)arg;
    struct quirc *q = quirc_new();
    if (!q || quirc_resize(q, GREY_W, GREY_H) < 0) {
        ESP_LOGE(TAG, "no memory for the QR decoder");
        q = NULL;
    }
    for (;;) {
        if (!s_want_view && !s_want_scan) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
            continue;
        }
        xSemaphoreTake(s_cam_lock, portMAX_DELAY);
        camera_fb_t *fb = esp_camera_fb_get();
        if (!fb) {
            xSemaphoreGive(s_cam_lock);
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        bool grey =
            fb->format == PIXFORMAT_GRAYSCALE && fb->width == GREY_W && fb->height == GREY_H;
        if (grey && s_want_view && xSemaphoreTake(s_grey_lock, 0) == pdTRUE) {
            memcpy(s_grey, fb->buf, GREY_W * GREY_H); /* the link task dithers this copy */
            s_grey_ok = true;
            xSemaphoreGive(s_grey_lock);
            xSemaphoreGive(s_new_grey);
        }
        if (grey && s_want_scan && q) {
            decode(q, fb->buf);
        }
        esp_camera_fb_return(fb);
        xSemaphoreGive(s_cam_lock);
    }
}

/* cammod's camera: the newest grey frame. It waits a little for a frame it has not
 * shown yet, so the viewfinder does not send the same picture twice. */
static bool hw_grey(void *ctx, const uint8_t **pix, int *w, int *h)
{
    (void)ctx;
    if (!s_camera_ok) {
        return false;
    }
    xSemaphoreTake(s_new_grey, pdMS_TO_TICKS(150));
    xSemaphoreTake(s_grey_lock, portMAX_DELAY);
    if (!s_grey_ok) {
        xSemaphoreGive(s_grey_lock);
        return false;
    }
    *pix = s_grey;
    *w = GREY_W;
    *h = GREY_H;
    return true;
}

static void hw_grey_done(void *ctx)
{
    (void)ctx;
    xSemaphoreGive(s_grey_lock);
}

static bool hw_photo(void *ctx, int w, int h, int quality, const uint8_t **jpg, uint32_t *len,
                     uint16_t *got_w, uint16_t *got_h)
{
    (void)ctx;
    (void)h;
    if (!s_camera_ok) {
        return false;
    }
    xSemaphoreTake(s_cam_lock, portMAX_DELAY); /* the camera task waits until photo_done */
    framesize_t size = photo_size(w, got_w, got_h);
    esp_camera_deinit();
    if (!camera_start(PIXFORMAT_JPEG, size, cammod_jpeg_q(quality))) {
        s_camera_ok = camera_start(PIXFORMAT_GRAYSCALE, GREY_SIZE, 12);
        xSemaphoreGive(s_cam_lock);
        return false;
    }
    drop_frames(SETTLE);
    s_photo_fb = esp_camera_fb_get();
    if (!s_photo_fb || s_photo_fb->format != PIXFORMAT_JPEG) {
        if (s_photo_fb) {
            esp_camera_fb_return(s_photo_fb);
            s_photo_fb = NULL;
        }
        esp_camera_deinit();
        s_camera_ok = camera_start(PIXFORMAT_GRAYSCALE, GREY_SIZE, 12);
        xSemaphoreGive(s_cam_lock);
        return false;
    }
    *jpg = s_photo_fb->buf;
    *len = (uint32_t)s_photo_fb->len;
    *got_w = (uint16_t)s_photo_fb->width;
    *got_h = (uint16_t)s_photo_fb->height;
    ESP_LOGI(TAG, "photo %ux%u, %u bytes", *got_w, *got_h, (unsigned)*len);
    return true;
}

static void hw_photo_done(void *ctx)
{
    (void)ctx;
    if (s_photo_fb) {
        esp_camera_fb_return(s_photo_fb);
        s_photo_fb = NULL;
    }
    esp_camera_deinit();
    s_camera_ok = camera_start(PIXFORMAT_GRAYSCALE, GREY_SIZE, 12);
    if (s_camera_ok) {
        drop_frames(SETTLE);
    }
    s_cam.no_camera = !s_camera_ok;
    xSemaphoreGive(s_cam_lock);
}

/* ---- The microphone (the audio link, record only) ----------------------------------------- */

static int hw_mic(void *ctx, int16_t *pcm, int n)
{
    (void)ctx;
    if (!s_mic_on) {
        return 0;
    }
    size_t got = 0;
    if (i2s_channel_read(s_mic, pcm, (size_t)n * sizeof(pcm[0]), &got, pdMS_TO_TICKS(100)) !=
        ESP_OK) {
        return 0;
    }
    return (int)(got / sizeof(pcm[0]));
}

static void hw_speaker(void *ctx, const int16_t *pcm, int n, uint32_t rate)
{
    (void)ctx;
    (void)pcm;
    (void)n;
    (void)rate; /* no speaker: caps says record only */
}

static void hw_power(void *ctx, bool mic, bool amp)
{
    (void)ctx;
    (void)amp;
    if (mic != s_mic_on) {
        if (mic) {
            i2s_channel_enable(s_mic);
        } else {
            i2s_channel_disable(s_mic);
        }
        s_mic_on = mic;
    }
}

static void mic_init(void)
{
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_frame_num = ADPCM_SAMPLES;
    ESP_ERROR_CHECK(i2s_new_channel(&cc, NULL, &s_mic));
    i2s_pdm_rx_config_t pc = {
        .clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(AUD_RATE),
        .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {.clk = PIN_PDM_CLK, .din = PIN_PDM_DIN},
    };
    ESP_ERROR_CHECK(i2s_channel_init_pdm_rx_mode(s_mic, &pc));
}

static void hw_other(void *ctx, uint8_t type, const uint8_t *p, int len, uint32_t now)
{
    (void)ctx;
    audmod_frame(&s_aud, type, p, len, now);
}

/* ---- The link ----------------------------------------------------------------------------- */

static void hw_send(void *ctx, const uint8_t *frame, int len)
{
    (void)ctx;
    uart_write_bytes(PDA_UART, frame, (size_t)len);
}

static void uart_init(void)
{
    uart_config_t c = {.baud_rate = PDA_BAUD,
                       .data_bits = UART_DATA_8_BITS,
                       .parity = UART_PARITY_DISABLE,
                       .stop_bits = UART_STOP_BITS_1,
                       .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
                       .source_clk = UART_SCLK_DEFAULT};
    ESP_ERROR_CHECK(uart_driver_install(PDA_UART, 4096, 4096, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(PDA_UART, &c));
    ESP_ERROR_CHECK(uart_set_pin(PDA_UART, PIN_TX, PIN_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

/* The camera task follows what the PDA asked for. */
static void follow(void)
{
    bool view = s_cam.pw > 0, scan = s_cam.scanning;
    if (view != s_want_view || scan != s_want_scan) {
        s_want_view = view;
        s_want_scan = scan;
        xTaskNotifyGive(s_cam_task);
    }
}

void app_main(void)
{
    s_cam_lock = xSemaphoreCreateMutex();
    s_grey_lock = xSemaphoreCreateMutex();
    s_code_lock = xSemaphoreCreateMutex();
    s_new_grey = xSemaphoreCreateBinary();
    s_grey = heap_caps_malloc(GREY_W * GREY_H, MALLOC_CAP_SPIRAM);
    uart_init();
    mic_init();

    cam_info_t in = {.version = CAM_PROTO_VERSION};
    snprintf(in.firmware, sizeof(in.firmware), "%s", FW_VERSION);
    s_camera_ok = s_grey && camera_start(PIXFORMAT_GRAYSCALE, GREY_SIZE, 12);
    camera_identify(&in);
    if (s_camera_ok) {
        drop_frames(SETTLE);
    }
    ESP_LOGI(TAG, "sensor %s, largest photo %ux%u%s", in.sensor, in.max_w, in.max_h,
             s_camera_ok ? "" : " (camera failed)");

    cammod_hw_t hw = {hw_send, hw_grey, hw_grey_done, hw_photo, hw_photo_done, hw_other, NULL};
    cammod_init(&s_cam, &hw, &in, true);
    s_cam.no_camera = !s_camera_ok;
    audmod_hw_t ahw = {hw_send, hw_mic, hw_speaker, hw_power, NULL};
    audmod_init(&s_aud, &ahw, AUD_CAP_RECORD, "Camera Module", FW_VERSION);
    xTaskCreatePinnedToCore(camera_task, "camera", 8192, NULL, 5, &s_cam_task, 1);

    cammod_started(&s_cam, now_ms()); /* INFO unasked: the PDA starts its session */
    static uint8_t buf[1024];
    for (;;) {
        /* Wait for the PDA's bytes, a code from the decoder (scanning), or until a module
         * has work, whichever is first. */
        uint32_t now = now_ms();
        int32_t due = cammod_next_ms(&s_cam, now), a = audmod_next_ms(&s_aud, now);
        if (a >= 0 && (due < 0 || a < due)) {
            due = a;
        }
        if (s_want_scan && (due < 0 || due > 20)) {
            due = 20; /* a code from the camera task is picked up within 20 ms */
        }
        TickType_t wait = due < 0 ? pdMS_TO_TICKS(1000) : pdMS_TO_TICKS(due);
        int n = uart_read_bytes(PDA_UART, buf, sizeof(buf), wait);
        now = now_ms();
        if (n > 0) {
            cammod_rx(&s_cam, buf, n, now);
        }
        static char code[CAM_CODE_MAX];
        int code_len = -1;
        uint8_t code_sym = CAM_SYM_QR;
        xSemaphoreTake(s_code_lock, portMAX_DELAY);
        if (s_code_ready) {
            code_len = s_code_len;
            code_sym = s_code_sym;
            memcpy(code, s_code_text, (size_t)code_len);
            s_code_ready = false;
        }
        xSemaphoreGive(s_code_lock);
        if (code_len >= 0) {
            cammod_code(&s_cam, code_sym, code, code_len, now);
        }
        cammod_tick(&s_cam, now);
        audmod_tick(&s_aud, now);
        follow();
    }
}
