/* fake_hal.c — minimal HAL for host unit tests (no display, manual clock). Almanac Desktop
 * builds it with PDA_HOST_REAL and supplies its own clock, random numbers, app heap and
 * log (desktop/core/desktop_hal.c). */
#include <stdio.h>
#include <stdlib.h>

#include <string.h>

#include "fs_posix.h"
#include "hal.h"
#include "ui/fb.h"

uint64_t g_fake_time_ms;
int g_fake_flush_calls;
int g_fake_flush_y0 = -1, g_fake_flush_y1 = -1;
int g_fake_wait_calls;

const hal_lcd_info_t *hal_lcd_info(void)
{
    static const hal_lcd_info_t lcd = {"jdi027", 240, 400, 147, true};
    return &lcd;
}

bool hal_lcd_init(void)
{
    return true;
}
bool hal_lcd_present(void)
{
    return true;
}
void hal_lcd_set_mode(hal_lcd_mode_t mode)
{
    (void)mode;
}
void hal_lcd_flush(const uint8_t *fb, int y0, int y1)
{
    (void)fb;
    g_fake_flush_calls++;
    g_fake_flush_y0 = y0;
    g_fake_flush_y1 = y1;
}

uint64_t hal_time_ms(void)
{
    return g_fake_time_ms;
}
void hal_restart(void)
{
}

void hal_fw_id(hal_fw_id_t *id)
{
    id->version = "test";
    id->build = 1;
    id->device = "test";
}

uint32_t hal_fw_slot(void)
{
    return 0;
}

bool hal_fw_trial(void)
{
    return false;
}

bool hal_fw_erase(uint32_t off, uint32_t n)
{
    return false;
}

bool hal_fw_write(uint32_t off, const void *buf, uint32_t n)
{
    return false;
}

void hal_fw_read(uint32_t off, void *buf, uint32_t n)
{
    memset(buf, 0xFF, n);
}

bool hal_fw_start(void)
{
    return false;
}

bool hal_fw_keep(void)
{
    return true;
}

int hal_keys_settle_ms(void)
{
    return 0;
}

void hal_delay_us(unsigned us)
{
    (void)us;
}
#ifndef PDA_HOST_REAL
void *hal_app_heap(size_t *size)
{
    static uint64_t heap[2u * 1024u * 1024u / 8u]; /* the device's 2 MB of PSRAM */
    *size = sizeof(heap);
    return heap;
}
#endif

void *hal_nfc_area(size_t *size)
{
    static uint64_t area[HAL_NFC_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_wxwatch_area(size_t *size)
{
    static uint64_t area[HAL_WXWATCH_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_fwupd_area(size_t *size)
{
    static uint64_t area[HAL_FWUPD_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_clip_area(size_t *size)
{
    static uint64_t area[HAL_CLIP_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_macro_area(size_t *size)
{
    static uint64_t area[HAL_MACRO_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_words_area(size_t *size)
{
    static uint64_t area[(1024u * 1024u) / 8u]; /* the 8 MB build's */
    *size = sizeof(area);
    return area;
}

void *hal_ctl_area(size_t *size)
{
    static uint64_t area[HAL_CTL_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_media_area(size_t *size)
{
    static uint64_t area[HAL_MEDIA_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_sched_area(size_t *size)
{
    static uint64_t area[HAL_SCHED_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_volbar_area(size_t *size)
{
    static uint64_t area[HAL_VOLBAR_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_tr_area(size_t *size)
{
    static uint64_t area[HAL_TR_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_alert_area(size_t *size)
{
    static uint64_t area[HAL_ALERT_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_handoff_area(size_t *size)
{
    static uint64_t area[HAL_HANDOFF_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_linknet_area(size_t *size)
{
    static uint64_t area[HAL_LINKNET_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_cell_area(size_t *size)
{
    static uint64_t area[HAL_CELL_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_kanji_area(size_t *size)
{
    static uint64_t area[HAL_KANJI_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_tpl_area(size_t *size)
{
    static uint64_t area[HAL_TPL_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_mail_area(size_t *size)
{
    static uint64_t area[HAL_MAIL_AREA_BYTES / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_ui_save_area(size_t *size)
{
    static uint8_t area[UI_APP_MAX_H * HAL_LCD_MAX_WIDTH / 2];
    *size = sizeof(area);
    return area;
}

void *hal_pkg_area(size_t *size)
{
    static uint64_t area[1024u * 1024u / 8u];
    *size = sizeof(area);
    return area;
}

void *hal_index_cache(size_t *size)
{
    static uint64_t area[2u * 1024u * 1024u / 8u]; /* 2 MB, as on the board */
    *size = sizeof(area);
    return area;
}

void *hal_lua_arena(size_t *size)
{
    static uint64_t arena[2u * 1024u * 1024u / 8u];
    *size = sizeof(arena);
    return arena;
}

#ifndef PDA_HOST_REAL
int64_t g_fake_rtc; /* UTC seconds; 0 = the clock was never set */

int64_t hal_rtc_get(void)
{
    return g_fake_rtc;
}
#endif
void hal_rtc_set(int64_t s)
{
    (void)s;
}

void hal_rtc_set_alarm(int64_t s)
{
    (void)s;
}

void hal_wait_for_event(int32_t timeout_ms)
{
    g_fake_wait_calls++;
    if (timeout_ms > 0) {
        g_fake_time_ms += (uint64_t)timeout_ms;
    }
}
void hal_signal_event(void) {}

/* no workers in the tests: the OS does background work in its own loop */
hal_worker_t *hal_worker_start(const char *name, bool (*fn)(void *arg), void *arg,
                               unsigned stack_bytes)
{
    (void)name;
    (void)fn;
    (void)arg;
    (void)stack_bytes;
    return NULL;
}
void hal_worker_wake(hal_worker_t *w)
{
    (void)w;
}
hal_mutex_t hal_mutex_new(void)
{
    return NULL;
}
void hal_mutex_lock(hal_mutex_t m)
{
    (void)m;
}
void hal_mutex_unlock(hal_mutex_t m)
{
    (void)m;
}

uint32_t hal_critical_enter(void)
{
    return 0;
}
void hal_critical_exit(uint32_t s)
{
    (void)s;
}

#ifndef PDA_HOST_REAL
void hal_vlog(hal_log_level_t level, const char *tag, const char *fmt, va_list ap)
{
    (void)level;
    if (getenv("PDA_TEST_LOG")) { /* PDA_TEST_LOG=1 shows the log while debugging a test */
        fprintf(stderr, "[%s] ", tag);
        vfprintf(stderr, fmt, ap);
        fputc('\n', stderr);
    }
}
void hal_log(hal_log_level_t level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    hal_vlog(level, tag, fmt, ap);
    va_end(ap);
}
#endif

bool hal_usb_host_present(void)
{
    return false;
}

bool hal_usb_share_card(bool share)
{
    fs_posix_share_card(share);
    return true;
}

bool hal_ir_send(const hal_ir_code_t *code)
{
    return code && code->count > 0;
}

bool hal_ir_busy(void)
{
    return false;
}

void hal_ir_learn(bool on)
{
    (void)on;
}

int hal_ir_learned(hal_ir_code_t *out)
{
    (void)out;
    return 0;
}

void hal_wifi_on(void) {}
void hal_wifi_off(void) {}
int g_fake_wifi_state = HAL_WIFI_OFF; /* tests that use the network set it */
int hal_wifi_state(void)
{
    return g_fake_wifi_state;
}
void hal_wifi_scan(void) {}
int hal_wifi_networks(hal_wifi_net_t *out, int cap)
{
    (void)out;
    (void)cap;
    return 0;
}
void hal_wifi_connect(const char *ssid, const char *password)
{
    (void)ssid;
    (void)password;
}
void hal_wifi_disconnect(void) {}
bool hal_wifi_ssid(char *out, int cap)
{
    (void)out;
    (void)cap;
    return false;
}
bool hal_wifi_address(char *out, int cap)
{
    (void)out;
    (void)cap;
    return false;
}
void hal_wifi_get_time(void) {}
int64_t hal_wifi_time(void)
{
    return 0;
}

void hal_bt_on(const char *name)
{
    (void)name;
}
void hal_bt_off(void) {}
int hal_bt_state(void)
{
    return HAL_BT_OFF;
}
void hal_bt_scan(bool pda_only)
{
    (void)pda_only;
}
int hal_bt_devices(hal_bt_dev_t *out, int cap)
{
    (void)out;
    (void)cap;
    return 0;
}
uint8_t *hal_bt_beam_buffer(void)
{
    return NULL;
}
bool hal_bt_beam_send(const hal_bt_dev_t *to, int len)
{
    (void)to;
    (void)len;
    return false;
}
const uint8_t *hal_bt_beam_received(int *len)
{
    *len = 0;
    return NULL;
}
void hal_bt_beam_done(void) {}

bool hal_bt_address(uint8_t addr[6], uint8_t *addr_type)
{
    (void)addr;
    (void)addr_type;
    return false;
}
void hal_bt_kbd_use(const hal_bt_dev_t *kb)
{
    (void)kb;
}
void hal_bt_kbd_pair(const hal_bt_dev_t *kb)
{
    (void)kb;
}
void hal_bt_kbd_cancel(void) {}
void hal_bt_kbd_forget(void) {}
int hal_bt_kbd_state(void)
{
    return HAL_BT_KBD_NONE;
}
uint32_t hal_bt_passkey(void)
{
    return 0;
}
bool hal_bt_kbd_device(hal_bt_dev_t *out)
{
    (void)out;
    return false;
}
void hal_bt_phone_use(const hal_bt_dev_t *phone)
{
    (void)phone;
}
void hal_bt_phone_pair(bool on)
{
    (void)on;
}
void hal_bt_phone_forget(void) {}
int hal_bt_phone_state(void)
{
    return HAL_BT_PHONE_NONE;
}
bool hal_bt_phone_device(hal_bt_dev_t *out)
{
    (void)out;
    return false;
}
uint8_t *hal_bt_link_request(int *len)
{
    *len = 0;
    return NULL;
}
void hal_bt_link_reply(int len)
{
    (void)len;
}
bool hal_bt_gatt_connect(const hal_bt_dev_t *dev)
{
    (void)dev;
    return false;
}
void hal_bt_gatt_disconnect(void) {}
bool hal_bt_gatt_read(const uint8_t svc[16], const uint8_t chr[16])
{
    (void)svc;
    (void)chr;
    return false;
}
bool hal_bt_gatt_write(const uint8_t svc[16], const uint8_t chr[16], const uint8_t *data, int len,
                       bool response)
{
    (void)svc;
    (void)chr;
    (void)data;
    (void)len;
    (void)response;
    return false;
}
bool hal_bt_gatt_subscribe(const uint8_t svc[16], const uint8_t chr[16], bool on)
{
    (void)svc;
    (void)chr;
    (void)on;
    return false;
}
int hal_bt_gatt_value(uint8_t *out, int cap, uint8_t chr[16])
{
    (void)out;
    (void)cap;
    (void)chr;
    return -1;
}

/* Headphones (HAL_VERSION 5): none without a radio. */
void hal_bt_audio_scan(void) {}
void hal_bt_audio_pair(const hal_bt_dev_t *dev)
{
    (void)dev;
}
void hal_bt_audio_use(const hal_bt_dev_t *dev)
{
    (void)dev;
}
void hal_bt_audio_forget(const hal_bt_dev_t *dev)
{
    (void)dev;
}
int hal_bt_audio_state(void)
{
    return HAL_BT_AUDIO_NONE;
}
bool hal_bt_audio_start(void)
{
    return false;
}
int hal_bt_audio_room(void)
{
    return 0;
}
int hal_bt_audio_write(const int16_t *lr, int frames)
{
    (void)lr;
    (void)frames;
    return 0;
}
uint32_t hal_bt_audio_played(void)
{
    return 0;
}
void hal_bt_audio_stop(void)
{
}
void hal_bt_audio_volume(int volume)
{
    (void)volume;
}

/* No built-in sound output. */
int hal_aout_caps(void)
{
    return 0;
}
bool hal_aout_jack_in(void)
{
    return false;
}
bool hal_aout_start(int where)
{
    (void)where;
    return false;
}
int hal_aout_room(void)
{
    return 0;
}
int hal_aout_write(const int16_t *lr, int frames)
{
    (void)lr;
    (void)frames;
    return 0;
}
uint32_t hal_aout_played(void)
{
    return 0;
}
void hal_aout_volume(int volume)
{
    (void)volume;
}
void hal_aout_stop(void)
{
}
/* A module for tests (test_module.c): none unless fake_exp_insert() put one in. */
static bool s_exp_in, s_exp_pwr;
static uint8_t s_exp_id[HAL_EXP_ID_SIZE];
static uint32_t s_exp_baud; /* the UART's speed, 0 = closed */
static int (*s_exp_i2c)(uint8_t, const uint8_t *, int, uint8_t *, int);
void fake_exp_insert(const uint8_t *id, int (*i2c)(uint8_t, const uint8_t *, int, uint8_t *, int))
{
    s_exp_in = id != NULL;
    if (id) {
        memcpy(s_exp_id, id, HAL_EXP_ID_SIZE);
    } else {
        s_exp_pwr = false;
        s_exp_baud = 0;
    }
    s_exp_i2c = i2c;
}
bool fake_exp_powered(void)
{
    return s_exp_pwr;
}
uint32_t fake_exp_baud(void)
{
    return s_exp_baud;
}
bool hal_exp_present(void)
{
    return s_exp_in;
}
void hal_exp_power(bool on)
{
    s_exp_pwr = on && s_exp_in;
    if (!s_exp_pwr) {
        s_exp_baud = 0;
    }
}
int hal_exp_read_id(uint8_t *buf, int len)
{
    if (!s_exp_pwr) {
        return -1;
    }
    int n = len < HAL_EXP_ID_SIZE ? len : HAL_EXP_ID_SIZE;
    memcpy(buf, s_exp_id, (size_t)n);
    return n;
}
bool hal_exp_uart_open(uint32_t baud)
{
    if (!s_exp_pwr) {
        return false;
    }
    s_exp_baud = baud;
    return true;
}
void hal_exp_uart_close(void)
{
    s_exp_baud = 0;
}

/* The module UART for tests (test_cam_proto.c): what the PDA wrote is kept for
 * fake_exp_uart_sent(); fake_exp_uart_feed() is what the module sends. */
static uint8_t s_uart_tx[8192], s_uart_rx[HAL_EXP_UART_RX];
static int s_uart_tx_n, s_uart_rx_n;
int hal_exp_uart_write(const uint8_t *data, int len)
{
    int n = len < (int)sizeof(s_uart_tx) - s_uart_tx_n ? len : (int)sizeof(s_uart_tx) - s_uart_tx_n;
    memcpy(s_uart_tx + s_uart_tx_n, data, (size_t)n);
    s_uart_tx_n += n;
    return n;
}
int hal_exp_uart_read(uint8_t *buf, int cap)
{
    int n = s_uart_rx_n < cap ? s_uart_rx_n : cap;
    memcpy(buf, s_uart_rx, (size_t)n);
    memmove(s_uart_rx, s_uart_rx + n, (size_t)(s_uart_rx_n - n));
    s_uart_rx_n -= n;
    return n;
}
int fake_exp_uart_feed(const uint8_t *data, int len)
{
    int n = len < HAL_EXP_UART_RX - s_uart_rx_n ? len : HAL_EXP_UART_RX - s_uart_rx_n;
    memcpy(s_uart_rx + s_uart_rx_n, data, (size_t)n);
    s_uart_rx_n += n;
    return n;
}
int fake_exp_uart_sent(uint8_t *buf, int cap)
{
    int n = s_uart_tx_n < cap ? s_uart_tx_n : cap;
    memcpy(buf, s_uart_tx, (size_t)n);
    memmove(s_uart_tx, s_uart_tx + n, (size_t)(s_uart_tx_n - n));
    s_uart_tx_n -= n;
    return n;
}
int hal_exp_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    return s_exp_pwr && s_exp_i2c ? s_exp_i2c(addr, tx, ntx, rx, nrx) : -1;
}

bool hal_exp_i2c_own(uint8_t addr)
{
    return addr == 0x34 || addr == 0x48 || addr == 0x51; /* as on Rev 0 */
}

bool hal_power_can_off(void)
{
    return false; /* unit tests never turn off */
}

unsigned hal_power_source(void)
{
    return 0;
}

int hal_battery_mv(void)
{
    return -1;
}

int hal_wheel_level(void)
{
    return -1;
}

void hal_light_set(int pct)
{
    (void)pct;
}

hal_tone_t g_fake_tones[HAL_TONES_MAX];
int g_fake_tones_n, g_fake_tones_times;
void hal_tones(const hal_tone_t *t, int n, int times)
{
    for (int i = 0; i < n; i++) {
        g_fake_tones[i] = t[i];
    }
    g_fake_tones_n = n;
    g_fake_tones_times = times;
}

int g_fake_tone_outs = HAL_TONE_BUZZER, g_fake_tone_out = HAL_TONE_BUZZER, g_fake_tone_volume;
int hal_tone_outs(void)
{
    return g_fake_tone_outs;
}

void hal_tone_out(int where, int volume)
{
    g_fake_tone_out = where;
    g_fake_tone_volume = volume;
}

int g_fake_tones_freed;
void hal_tones_free(void)
{
    g_fake_tones_freed++;
}

bool hal_touch_needs_cal(void)
{
    return false;
}

void hal_touch_raw(bool on)
{
    (void)on;
}

bool hal_touch_set_cal(const int32_t raw[6], const int32_t px[6])
{
    (void)raw;
    (void)px;
    return true;
}

void hal_power_doze(bool on)
{
    (void)on;
}

bool hal_power_nap(int32_t ms)
{
    (void)ms;
    return false;
}

bool hal_torch_present(void)
{
    return false;
}

void hal_torch_set(int pct)
{
    (void)pct;
}

void hal_torch_flash(bool on)
{
    (void)on;
}

bool hal_power_off(int64_t wake_rtc, const void *keep, size_t len)
{
    (void)wake_rtc;
    (void)keep;
    (void)len;
    return false;
}

hal_wake_t hal_power_wake_cause(void)
{
    return HAL_WAKE_COLD;
}

size_t hal_power_resume(void *out, size_t cap)
{
    (void)out;
    (void)cap;
    return 0;
}

#ifndef PDA_HOST_REAL
uint32_t hal_random(void)
{
    static uint32_t x = 12345;
    x = x * 1103515245u + 12345u;
    return x;
}
#endif

const pda_app_t *hal_native_open(const char *dir, const char *native,
                                 const struct pda_api_table *table, char *err, int cap)
{
    (void)dir;
    (void)native;
    (void)table;
    snprintf(err, (size_t)cap, "no native apps in unit tests");
    return NULL;
}

int hal_native_machine(void)
{
    return 0; /* Arm */
}

void hal_native_close(void)
{
}

/* fs_posix.c charges the device-speed mode's storage times (sim/speed.h): nothing here. */
void speed_fs(bool sd, bool write, int bytes)
{
    (void)sd;
    (void)write;
    (void)bytes;
}

void speed_exclude_begin(void)
{
}

void speed_exclude_end(void)
{
}

/* A plain device: everything hal.h has functions for, no built-in serial or I2C parts
 * (test_part.c puts some in). */
static const hal_part_t *s_parts;
static int s_parts_n;
static unsigned s_parts_on;
void fake_parts(const hal_part_t *parts, int n)
{
    s_parts = parts;
    s_parts_n = n;
    s_parts_on = 0;
}
bool fake_part_powered(int i)
{
    return (s_parts_on >> i) & 1u;
}
uint32_t hal_features(void)
{
    return HAL_FEAT(PDA_FEAT_WIFI) | HAL_FEAT(PDA_FEAT_BLUETOOTH) | HAL_FEAT(PDA_FEAT_NFC) |
           HAL_FEAT(PDA_FEAT_COLOR) | HAL_FEAT(PDA_FEAT_TOUCH) | HAL_FEAT(PDA_FEAT_CARD) |
           HAL_FEAT(PDA_FEAT_MODULES) | HAL_FEAT(PDA_FEAT_SOUND) | HAL_FEAT(PDA_FEAT_VIBRATE);
}
hal_keypad_t g_fake_keypad = HAL_KEYPAD_NONE;
hal_keypad_t hal_keypad(void)
{
    return g_fake_keypad;
}
bool hal_lid_info(int *width, int *height)
{
    *width = *height = 0;
    return false;
}
bool hal_lid_closed(void)
{
    return false;
}
void hal_lid_flush(const uint8_t *px)
{
    (void)px;
}

hal_lid_kind_t hal_lid_kind(void)
{
    return HAL_LID_MEMORY;
}

void hal_lid_refresh(const uint8_t *px)
{
    hal_lid_flush(px);
}

bool hal_lid_light_present(void)
{
    return false;
}

void hal_lid_light(int pct)
{
    (void)pct;
}
int hal_part_count(void)
{
    return s_parts_n;
}
const hal_part_t *hal_part(int i)
{
    return &s_parts[i];
}
void hal_part_power(int i, bool on)
{
    s_parts_on = on ? s_parts_on | 1u << i : s_parts_on & ~(1u << i);
}
bool hal_part_uart_open(int i, uint32_t baud)
{
    (void)baud;
    return fake_part_powered(i);
}
void hal_part_uart_close(int i)
{
    (void)i;
}
int hal_part_uart_write(int i, const uint8_t *data, int len)
{
    (void)i;
    (void)data;
    return len;
}
int hal_part_uart_read(int i, uint8_t *buf, int cap)
{
    (void)i;
    (void)buf;
    (void)cap;
    return 0;
}
int hal_part_i2c(int i, uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx)
{
    (void)i;
    (void)addr;
    (void)tx;
    (void)ntx;
    (void)rx;
    (void)nrx;
    return -1;
}

bool hal_is_const(const void *p)
{
    (void)p;
    return true;
}
