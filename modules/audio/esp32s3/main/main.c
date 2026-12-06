/*
 * main.c — the audio module's firmware on a Seeed XIAO ESP32S3 (docs/audio.md): the PDA's
 * UART, an ICS-43434 I2S microphone, a MAX98357A I2S amplifier and its speaker. What the
 * module does is modules/audio/src/audmod.c (the same code the simulator runs); this file
 * gives it the pins. UNTESTED ON HARDWARE, and not yet compiled (ESP-IDF did not fit on the
 * development PC's disk, 2026-12-06): see ../README.md.
 *
 * Pins (XIAO ESP32S3 labels / GPIO):
 *   D6 / GPIO43  UART TX to the PDA      D7 / GPIO44  UART RX from the PDA
 *   D1 / GPIO2   microphone BCLK         D2 / GPIO3   microphone WS
 *   D3 / GPIO4   microphone SD (data)    D4 / GPIO5   amplifier DIN
 *   D0 / GPIO1   amplifier BCLK          D10 / GPIO9  amplifier LRCLK
 *   D5 / GPIO6   amplifier SD_MODE (low = shut down, < 2 uA)
 *   D8 / GPIO7   microphone power (its VDD, ~0.5 mA, straight from the pin)
 *   D9 / GPIO8   headphone jack's switch (low = plugged in; the amplifier stays off)
 * The microphone and amplifier have their own I2S controllers (I2S0 in, I2S1 out), so
 * each runs at its own rate.
 */
#include <string.h>

#include "audmod.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "audio"

#define PIN_TX       43
#define PIN_RX       44
#define PIN_BCLK     2
#define PIN_WS       3
#define PIN_MIC_SD   4
#define PIN_AMP_DIN  5
#define PIN_AMP_EN   6
#define PIN_MIC_PWR  7
#define PIN_JACK     8
#define PIN_AMP_BCLK 1
#define PIN_AMP_WS   9

#define PDA_UART   UART_NUM_1
#define PDA_BAUD   921600 /* the module's ID EEPROM says the same */
#define FW_VERSION "esp32s3 0.1"

static audmod_t s_mod;
static i2s_chan_handle_t s_rx, s_tx;
static bool s_rx_on, s_tx_on;
static uint32_t s_tx_rate = AUD_RATE;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void hw_send(void *ctx, const uint8_t *data, int len)
{
    (void)ctx;
    uart_write_bytes(PDA_UART, data, (size_t)len);
}

/* The ICS-43434 sends 24 bits left-justified in 32-bit slots on the left channel. */
static int hw_mic(void *ctx, int16_t *pcm, int n)
{
    (void)ctx;
    static int32_t raw[ADPCM_SAMPLES];
    if (!s_rx_on || n > ADPCM_SAMPLES) {
        return 0;
    }
    size_t got = 0;
    if (i2s_channel_read(s_rx, raw, (size_t)n * sizeof(raw[0]), &got, pdMS_TO_TICKS(100)) !=
        ESP_OK) {
        return 0;
    }
    int k = (int)(got / sizeof(raw[0]));
    for (int i = 0; i < k; i++) {
        pcm[i] = (int16_t)(raw[i] >> 16);
    }
    return k;
}

static void hw_speaker(void *ctx, const int16_t *pcm, int n, uint32_t rate)
{
    (void)ctx;
    if (!s_tx_on) {
        return;
    }
    if (rate != s_tx_rate) {
        i2s_std_clk_config_t clk = I2S_STD_CLK_DEFAULT_CONFIG(rate);
        i2s_channel_disable(s_tx);
        i2s_channel_reconfig_std_clock(s_tx, &clk);
        i2s_channel_enable(s_tx);
        s_tx_rate = rate;
    }
    size_t done = 0;
    i2s_channel_write(s_tx, pcm, (size_t)n * sizeof(pcm[0]), &done, pdMS_TO_TICKS(200));
}

/* Only the parts in use are powered: the microphone while recording, the amplifier while
 * playing (and not with headphones in). */
static void hw_power(void *ctx, bool mic, bool amp)
{
    (void)ctx;
    if (mic != s_rx_on) {
        gpio_set_level(PIN_MIC_PWR, mic);
        if (mic) {
            vTaskDelay(pdMS_TO_TICKS(5)); /* its start-up (datasheet: up to 2^18 clocks to settle;
                                           * the first block is quiet anyway) */
            i2s_channel_enable(s_rx);
        } else {
            i2s_channel_disable(s_rx);
        }
        s_rx_on = mic;
    }
    if (amp != s_tx_on) {
        if (amp) {
            i2s_channel_enable(s_tx);
        } else {
            i2s_channel_disable(s_tx);
        }
        gpio_set_level(PIN_AMP_EN, amp && gpio_get_level(PIN_JACK) != 0);
        s_tx_on = amp;
    }
}

static void pins_init(void)
{
    gpio_config_t out = {.pin_bit_mask = (1ULL << PIN_AMP_EN) | (1ULL << PIN_MIC_PWR),
                         .mode = GPIO_MODE_OUTPUT};
    gpio_config(&out);
    gpio_set_level(PIN_AMP_EN, 0);
    gpio_set_level(PIN_MIC_PWR, 0);
    gpio_config_t in = {.pin_bit_mask = 1ULL << PIN_JACK,
                        .mode = GPIO_MODE_INPUT,
                        .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config(&in);
}

static void i2s_init(void)
{
    i2s_chan_config_t rxc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    rxc.dma_frame_num = ADPCM_SAMPLES;
    ESP_ERROR_CHECK(i2s_new_channel(&rxc, NULL, &s_rx));
    i2s_std_config_t rx = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUD_RATE),
        .slot_cfg =
            I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {.mclk = I2S_GPIO_UNUSED,
                     .bclk = PIN_BCLK,
                     .ws = PIN_WS,
                     .dout = I2S_GPIO_UNUSED,
                     .din = PIN_MIC_SD},
    };
    rx.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_rx, &rx));

    /* The amplifier on the second controller, with its own BCLK and LRCLK: it plays at
     * the file's rate while the microphone stays at 16 kHz. */
    i2s_chan_config_t txc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    txc.dma_frame_num = ADPCM_SAMPLES;
    ESP_ERROR_CHECK(i2s_new_channel(&txc, &s_tx, NULL));
    i2s_std_config_t tx = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUD_RATE),
        .slot_cfg =
            I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {.mclk = I2S_GPIO_UNUSED,
                     .bclk = PIN_AMP_BCLK,
                     .ws = PIN_AMP_WS,
                     .dout = PIN_AMP_DIN,
                     .din = I2S_GPIO_UNUSED},
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_tx, &tx));
}

static void uart_init(void)
{
    uart_config_t c = {.baud_rate = PDA_BAUD,
                       .data_bits = UART_DATA_8_BITS,
                       .parity = UART_PARITY_DISABLE,
                       .stop_bits = UART_STOP_BITS_1,
                       .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
                       .source_clk = UART_SCLK_DEFAULT};
    ESP_ERROR_CHECK(uart_driver_install(PDA_UART, 8192, 8192, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(PDA_UART, &c));
    ESP_ERROR_CHECK(uart_set_pin(PDA_UART, PIN_TX, PIN_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

void app_main(void)
{
    pins_init();
    i2s_init();
    uart_init();
    audmod_hw_t hw = {hw_send, hw_mic, hw_speaker, hw_power, NULL};
    audmod_init(&s_mod, &hw, AUD_CAP_RECORD | AUD_CAP_PLAY, "Audio Module", FW_VERSION);
    ESP_LOGI(TAG, "ready");
    static uint8_t buf[512];
    for (;;) {
        /* Wait for the PDA's bytes, or until the module has work (a block to record or
         * play), whichever is first. */
        int32_t due = audmod_next_ms(&s_mod, now_ms());
        TickType_t wait = due < 0 ? pdMS_TO_TICKS(1000) : pdMS_TO_TICKS(due);
        int n = uart_read_bytes(PDA_UART, buf, sizeof(buf), wait);
        if (n > 0) {
            audmod_rx(&s_mod, buf, n, now_ms());
        }
        audmod_tick(&s_mod, now_ms());
    }
}
