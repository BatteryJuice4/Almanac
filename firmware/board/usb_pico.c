/*
 * usb_pico.c — the USB device: serial console + the microSD card as a drive (mass
 * storage) + the Raspberry Pi reset interface, on TinyUSB in its own FreeRTOS task.
 *
 * UNTESTED ON HARDWARE (no board available yet). Built against pico-sdk 2.3.1 and its
 * TinyUSB 0.18.
 *
 * - The task blocks in tud_task_ext() until the USB interrupt queues work; nothing polls.
 * - stdio: a small stdio driver over CDC replaces pico_stdio_usb, whose writers call
 *   tud_task() themselves. Here only the USB task does; writers just fill the TX FIFO.
 * - Mass storage: the drive reports "no medium" until the OS shares the card
 *   (hal_usb_share_card(true), when the USB Sync screen opens), then one UNIT ATTENTION
 *   so the host reads it afresh. Sectors go straight to the card (fs_board_card_io(),
 *   which holds the storage lock), 16 KB per callback (CFG_TUD_MSC_EP_BUFSIZE) as one
 *   multi-block SD write, so the card's per-command overhead is paid rarely. START STOP
 *   UNIT with eject (the computer's Eject), pulling the card, and unplugging post EVT_USB.
 * - Speed estimate (not measured yet): USB full speed moves ~1 MB/s; 16 KB takes ~16 ms
 *   on the bus plus ~6 ms to write at 25 MHz SPI, so ~650-750 KB/s for large files. The
 *   console's `sdbench` measures the card side on the device.
 * - IDs: Raspberry Pi's VID with the SDK's CDC PID (so tools/flash.sh and picotool keep
 *   finding the board), bcdDevice 2.00 so hosts that cached the CDC-only descriptors
 *   enumerate again. A product needs its own PID before release (docs/decisions.md).
 */
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "pico/stdio.h"
#include "pico/stdio/driver.h"
#include "pico/unique_id.h"
#include "pico/usb_reset.h"
#include "tusb.h"

#include "board.h"
#include "hal.h"
#include "os/evt.h"

#define TAG "usb"

#define USB_VID 0x2E8A /* Raspberry Pi */
#define USB_PID 0x0009 /* Pico SDK CDC; see the header */

#define SYNC_IDLE_MS    300
#define USB_STACK_WORDS 1024

enum { ITF_CDC = 0, ITF_CDC_DATA, ITF_RESET, ITF_MSC, ITF_COUNT };
_Static_assert(ITF_RESET == PICO_USB_RESET_MS_OS_20_DESCRIPTOR_ITF, "reset interface number");

enum { STR_LANG = 0, STR_MANUF, STR_PRODUCT, STR_SERIAL, STR_CDC, STR_RESET, STR_MSC, STR_COUNT };

#define EP_CDC_NOTIF 0x81
#define EP_CDC_OUT   0x02
#define EP_CDC_IN    0x82
#define EP_MSC_OUT   0x03
#define EP_MSC_IN    0x83

#define CONFIG_LEN                                                                                 \
    (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + TUD_RPI_RESET_DESC_LEN + TUD_MSC_DESC_LEN)
#define CONFIG_NO_MSC_LEN (CONFIG_LEN - TUD_MSC_DESC_LEN)

/* ---- Descriptors ----------------------------------------------------------------------- */

static const tusb_desc_device_t s_dev = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0210, /* BOS with the MS OS 2.0 descriptor for the reset interface */
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VID,
    .idProduct = USB_PID,
    .bcdDevice = 0x0200,
    .iManufacturer = STR_MANUF,
    .iProduct = STR_PRODUCT,
    .iSerialNumber = STR_SERIAL,
    .bNumConfigurations = 1,
};

static const uint8_t s_config[CONFIG_LEN] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, CONFIG_LEN, 0, 250),
    TUD_CDC_DESCRIPTOR(ITF_CDC, STR_CDC, EP_CDC_NOTIF, 8, EP_CDC_OUT, EP_CDC_IN, 64),
    TUD_RPI_RESET_DESCRIPTOR(ITF_RESET, STR_RESET),
    TUD_MSC_DESCRIPTOR(ITF_MSC, STR_MSC, EP_MSC_OUT, EP_MSC_IN, 64),
};

/* PSRAM boards whose PSRAM failed: the MSC buffer is in PSRAM (usb/tusb_config.h), so the
 * drive is left out and the console and reset interface still work. */
static const uint8_t s_config_no_msc[CONFIG_NO_MSC_LEN] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_MSC, 0, CONFIG_NO_MSC_LEN, 0, 250),
    TUD_CDC_DESCRIPTOR(ITF_CDC, STR_CDC, EP_CDC_NOTIF, 8, EP_CDC_OUT, EP_CDC_IN, 64),
    TUD_RPI_RESET_DESCRIPTOR(ITF_RESET, STR_RESET),
};

/* True if the drive can be offered: always without PSRAM, else only if PSRAM works. */
static bool msc_usable(void)
{
#if PDA_HAS_PSRAM
    return board_psram_ok();
#else
    return true;
#endif
}

static char s_serial[PICO_UNIQUE_BOARD_ID_SIZE_BYTES * 2 + 1];

static const char *const s_strings[STR_COUNT] = {
    [STR_MANUF] = "Almanac",       [STR_PRODUCT] = "Almanac", [STR_SERIAL] = s_serial,
    [STR_CDC] = "Almanac console", [STR_RESET] = "Reset",      [STR_MSC] = "Almanac data",
};

const uint8_t *tud_descriptor_device_cb(void)
{
    return (const uint8_t *)&s_dev;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return msc_usable() ? s_config : s_config_no_msc;
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    static uint16_t out[32];
    if (!s_serial[0]) {
        pico_get_unique_board_id_string(s_serial, sizeof(s_serial));
    }
    int len;
    if (index == STR_LANG) {
        out[1] = 0x0409; /* English */
        len = 1;
    } else {
        if (index >= STR_COUNT || !s_strings[index]) {
            return NULL;
        }
        const char *s = s_strings[index];
        for (len = 0; len < 31 && s[len]; len++) {
            out[1 + len] = (uint8_t)s[len];
        }
    }
    out[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * len + 2));
    return out;
}

/* ---- State ----------------------------------------------------------------------------- */

static volatile bool s_host;      /* configured by a computer */
static volatile bool s_shared;    /* the drive is visible */
static volatile bool s_attention; /* report "medium changed" once after sharing */

static void post(int what)
{
    evt_post_ctl(EVT_USB, 0, what);
}

bool hal_usb_host_present(void)
{
    return s_host;
}

bool hal_usb_share_card(bool share)
{
    if (share) {
        if (!msc_usable()) {
            LOG_W(TAG, "no USB drive: PSRAM not working");
            return false;
        }
        if (fs_board_share_card(true) < 0) {
            return false; /* no usable card */
        }
        s_attention = true;
        s_shared = true;
    } else {
        s_shared = false;
        fs_board_share_card(false);
    }
    return true;
}

/* A transfer failed: if the card was pulled out, the sync is over. */
static void io_failed(void)
{
    if (s_shared && !fs_board_card_present()) {
        LOG_W(TAG, "card removed during sync");
        post(HAL_USB_EJECTED);
    }
}

/* ---- Device state callbacks (USB task) ------------------------------------------------- */

void tud_mount_cb(void)
{
    s_host = true;
    LOG_I(TAG, "configured by a computer");
    post(HAL_USB_HOST);
}

void tud_umount_cb(void)
{
    s_host = false;
    post(HAL_USB_GONE);
}

void tud_suspend_cb(bool remote_wakeup_en)
{
    (void)remote_wakeup_en;
    /* Unplugged (the Pico 2 W cannot see VBUS) or the computer went to sleep. */
    if (s_host) {
        s_host = false;
        post(HAL_USB_GONE);
    }
}

void tud_resume_cb(void)
{
    if (tud_mounted() && !s_host) {
        s_host = true;
        post(HAL_USB_HOST);
    }
}

/* ---- Mass storage callbacks (USB task) ------------------------------------------------- */

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16],
                        uint8_t product_rev[4])
{
    (void)lun;
    memcpy(vendor_id, "Almanac ", 8);
    memcpy(product_id, "Data            ", 16);
    memcpy(product_rev, "1.0 ", 4);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun)
{
    if (!s_shared) {
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00); /* medium not present */
        return false;
    }
    if (s_attention) {
        s_attention = false;
        tud_msc_set_sense(lun, SCSI_SENSE_UNIT_ATTENTION, 0x28, 0x00); /* medium changed */
        return false;
    }
    return true;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *block_count, uint16_t *block_size)
{
    (void)lun;
    *block_count = s_shared ? fs_board_card_sectors() : 0;
    *block_size = 512;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject)
{
    (void)lun;
    (void)power_condition;
    if (load_eject && !start && s_shared) {
        fs_board_card_sync();
        LOG_I(TAG, "drive ejected by the computer");
        post(HAL_USB_EJECTED);
    }
    return true;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *buffer,
                          uint32_t bufsize)
{
    (void)lun;
    if (!s_shared || offset != 0 || bufsize % 512) {
        return -1;
    }
    if (!fs_board_card_io(false, lba, buffer, bufsize / 512)) {
        io_failed();
        return -1;
    }
    return (int32_t)bufsize;
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer,
                           uint32_t bufsize)
{
    (void)lun;
    if (!s_shared || offset != 0 || bufsize % 512) {
        return -1;
    }
    if (!fs_board_card_io(true, lba, buffer, bufsize / 512)) {
        io_failed();
        return -1;
    }
    return (int32_t)bufsize;
}

bool tud_msc_is_writable_cb(uint8_t lun)
{
    (void)lun;
    return true;
}

int32_t tud_msc_scsi_cb(uint8_t lun, const uint8_t scsi_cmd[16], void *buffer, uint16_t bufsize)
{
    (void)buffer;
    (void)bufsize;
    switch (scsi_cmd[0]) {
    case 0x35: /* SYNCHRONIZE CACHE (10) */
        if (s_shared) {
            fs_board_card_sync();
        }
        return 0;
    default:
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00); /* invalid command */
        return -1;
    }
}

/* ---- stdio over CDC -------------------------------------------------------------------- */

static void (*s_rx_fn)(void *);
static void *s_rx_param;

static void cdc_out_chars(const char *buf, int len)
{
    if (!tud_inited() || !tud_cdc_connected()) {
        return; /* no terminal: drop, as pico_stdio_usb does */
    }
    bool running = xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
    int waits = 0;
    while (len > 0) {
        uint32_t n = tud_cdc_write(buf, (uint32_t)len);
        buf += n;
        len -= (int)n;
        if (len > 0) {
            tud_cdc_write_flush();
            if (!running || ++waits > 50) {
                return; /* the host stopped reading: drop the rest */
            }
            vTaskDelay(pdMS_TO_TICKS(2));
        }
    }
    tud_cdc_write_flush();
}

static void cdc_out_flush(void)
{
    if (tud_inited()) {
        tud_cdc_write_flush();
    }
}

static int cdc_in_chars(char *buf, int len)
{
    if (!tud_inited() || !tud_cdc_available()) {
        return PICO_ERROR_NO_DATA;
    }
    int n = (int)tud_cdc_read(buf, (uint32_t)len);
    return n ? n : PICO_ERROR_NO_DATA;
}

static void cdc_set_rx_callback(void (*fn)(void *), void *param)
{
    s_rx_fn = fn;
    s_rx_param = param;
}

void tud_cdc_rx_cb(uint8_t itf)
{
    (void)itf;
    if (s_rx_fn) {
        s_rx_fn(s_rx_param); /* task context */
    }
}

static stdio_driver_t s_stdio = {
    .out_chars = cdc_out_chars,
    .out_flush = cdc_out_flush,
    .in_chars = cdc_in_chars,
    .set_chars_available_callback = cdc_set_rx_callback,
#if PICO_STDIO_ENABLE_CRLF_SUPPORT
    .crlf_enabled = PICO_STDIO_DEFAULT_CRLF,
#endif
};

/* ---- Task ------------------------------------------------------------------------------ */

static void usb_task(void *param)
{
    (void)param;
    tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_AUTO};
    tusb_init(0, &init);
    stdio_set_driver_enabled(&s_stdio, true);
    for (;;) {
        tud_task_ext(UINT32_MAX, false);
    }
}

void usb_pico_start(void)
{
    TaskHandle_t t;
    xTaskCreate(usb_task, "usb", USB_STACK_WORDS, NULL, tskIDLE_PRIORITY + 3, &t);
    vTaskCoreAffinitySet(t, 1u << 0);
}

bool usb_pico_wait_terminal(uint32_t ms)
{
    for (uint32_t waited = 0; waited < ms; waited += 50) {
        if (tud_inited() && tud_cdc_connected()) {
            return true;
        }
        if (waited >= 500 && !(tud_inited() && tud_mounted())) {
            return false; /* no computer, just power */
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    return false;
}
