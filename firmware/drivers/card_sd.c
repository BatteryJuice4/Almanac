/*
 * card_sd.c — a microSD card on SPI: the bus for sd_spi.c, the card's power gate, the
 * card-detect switch, and when to mount and power down (drivers/card.h). Any chip.
 *
 * pins.h:
 *   PIN_SD_INST       spi     =0            which of the chip's SPI blocks
 *   PIN_SD_SCK        spi.sck
 *   PIN_SD_MOSI       spi.mosi
 *   PIN_SD_MISO       spi.miso
 *   PIN_SD_CS         out
 *   PIN_SD_PWR        out                   its load switch, high = on
 *   PIN_SD_DET        in      !PDA_SD_NO_DETECT|TCA_SD_DET   the socket's switch, low = a card is in
 *   TCA_SD_DET        tca?                  or the switch on a TCA8418 spare pin (Rev 0), read
 *                                           before each access like the pin
 *
 * UNTESTED ON HARDWARE (no board available yet). The protocol layers (drivers/sd_spi.c,
 * drivers/fat_vol.c) are tested on the host against a simulated card
 * (tests/unit/test_sd.c).
 *
 * Power (CLAUDE.md §3): the card is unpowered until the first /sd access. It is powered,
 * initialised and mounted then, and unmounted and switched off SD_IDLE_MS after the last
 * handle closes. While it is off, CS/SCK/MOSI are driven low and MISO floats with no
 * pull, so nothing back-powers the card through its I/O pins.
 *
 * Card detect: PIN_SD_DET low = card in (the socket switch closes to GND; internal
 * pull-up). It is read before each access, so pulling the card is noticed at the next
 * operation; no interrupt is needed. Build with PDA_SD_NO_DETECT for a socket without
 * the switch (the card is then assumed present and a failed start is retried after
 * SD_RETRY_MS).
 */
#include "drivers/card.h"
#ifdef TCA_SD_DET
#include "drivers/keys_tca8418.h"
#endif
#include "drivers/fat_vol.h"
#include "drivers/sd_spi.h"
#include "hal.h"
#include "pins.h"
#include "port.h"

#define TAG "sd"

#define SLOW_HZ 400000u /* initialisation: <= 400 kHz (SD spec 4.2) */
#ifndef PDA_SD_FAST_HZ
#define PDA_SD_FAST_HZ 25000000u /* SD default speed maximum (SD spec 4.2); USB sync needs it */
#endif
#define SAFE_HZ     (PDA_SD_FAST_HZ / 2) /* after an I/O error at full speed (long wires) */
#define POWER_UP_MS 10                   /* supply ramp + the spec's 1 ms before the first clocks */
#define SD_IDLE_MS  3000                 /* power down this long after the last handle closes */
#define SD_RETRY_MS 5000 /* PDA_SD_NO_DETECT: wait before trying a failed card again */

static const port_spi_t s_spi = {PIN_SD_INST, PIN_SD_SCK, PIN_SD_MOSI, PIN_SD_MISO, 0};
static sd_card_t s_card;
static bool s_powered;
static bool s_failed; /* this insertion did not work: don't keep retrying */
static uint32_t s_failed_at;
static port_timer_t s_idle;
static bool s_shared; /* lent to the computer over USB */
static unsigned s_fast_hz = PDA_SD_FAST_HZ;

static bool card_in(void)
{
#if defined(PDA_SD_NO_DETECT)
    return true;
#elif defined(TCA_SD_DET)
    uint32_t lv;
    return !keys_tca8418_inputs(&lv) || !(lv >> TCA_SD_DET & 1u); /* no TCA8418 yet: try the card */
#else
    return !port_pin_get(PIN_SD_DET);
#endif
}

/* ---- Bus for sd_spi.c ------------------------------------------------------------------ */

static void b_select(void *ctx, bool on)
{
    port_pin_set(PIN_SD_CS, !on);
}

static void b_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n)
{
    port_spi_xfer(&s_spi, tx, rx, n, 0xFF);
}

static void b_set_fast(void *ctx, bool fast)
{
    unsigned hz = port_spi_speed(&s_spi, fast ? s_fast_hz : SLOW_HZ);
    if (fast) {
        LOG_D(TAG, "SPI clock %u Hz", hz);
    }
}

static void b_delay(void *ctx, unsigned ms)
{
    port_sleep_ms(ms);
}

static uint32_t b_millis(void *ctx)
{
    return (uint32_t)(port_time_us() / 1000);
}

static const sd_bus_t s_bus = {NULL, b_select, b_xfer, b_set_fast, b_delay, b_millis};

/* ---- Block device for fat_vol.c -------------------------------------------------------- */

/* After a failed transfer at full speed, halves the clock for good and says to retry. */
static bool slow_down(void)
{
    if (s_fast_hz <= SAFE_HZ || !card_in()) {
        return false;
    }
    s_fast_hz = SAFE_HZ;
    unsigned hz = port_spi_speed(&s_spi, s_fast_hz);
    LOG_W(TAG, "I/O error at full speed; SPI clock now %u Hz", hz);
    return true;
}

static bool blk_read(void *ctx, uint32_t lba, uint8_t *buf, uint32_t n)
{
    int rc = sd_read(&s_card, lba, buf, n);
    if (rc != SD_OK && slow_down()) {
        rc = sd_read(&s_card, lba, buf, n);
    }
    if (rc != SD_OK) {
        LOG_W(TAG, "read %lu+%lu failed (%d)", (unsigned long)lba, (unsigned long)n, rc);
    }
    return rc == SD_OK;
}

static bool blk_write(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t n)
{
    int rc = sd_write(&s_card, lba, buf, n);
    if (rc != SD_OK && slow_down()) {
        rc = sd_write(&s_card, lba, buf, n);
    }
    if (rc != SD_OK) {
        LOG_W(TAG, "write %lu+%lu failed (%d)", (unsigned long)lba, (unsigned long)n, rc);
    }
    return rc == SD_OK;
}

static bool blk_sync(void *ctx)
{
    return sd_sync(&s_card) == SD_OK;
}

static fat_blk_t s_blk = {NULL, blk_read, blk_write, blk_sync, 0};

/* ---- Power ----------------------------------------------------------------------------- */

static void park_pins(void)
{
    port_pin(PIN_SD_CS, PORT_LOW);
    port_pin(PIN_SD_SCK, PORT_LOW);
    port_pin(PIN_SD_MOSI, PORT_LOW);
    port_pin(PIN_SD_MISO, PORT_FLOAT);
}

static void power_on(void)
{
    port_pin_set(PIN_SD_PWR, true);
    port_sleep_ms(POWER_UP_MS);
    port_pin(PIN_SD_MISO, PORT_PULLUP); /* SD spec 6.3: pull-ups on the data lines; opening
                                         * the bus leaves a pin's pull as it is */
    port_spi_open(&s_spi, SLOW_HZ);
    port_pin_set(PIN_SD_CS, true);
    s_powered = true;
}

static void power_off(void)
{
    if (!s_powered) {
        return;
    }
    port_spi_close(&s_spi);
    park_pins();
    port_pin_set(PIN_SD_PWR, false);
    s_powered = false;
    s_card.type = SD_TYPE_NONE;
    LOG_D(TAG, "card powered down");
}

static void idle_cb(void)
{
    if (!card_trylock()) {
        port_timer_start(s_idle); /* storage busy: try again later */
        return;
    }
    if (!s_shared && fat_vol_open_count(FAT_VOL_SD) == 0) {
        fat_vol_unmount(FAT_VOL_SD);
        power_off();
    }
    card_unlock();
}

/* Powers up and initialises the card if it is not running yet. */
static int card_start(void)
{
    if (s_powered && s_card.type != SD_TYPE_NONE) {
        return 0;
    }
    power_on();
    int rc = sd_init(&s_card, &s_bus);
    if (rc != SD_OK) {
        LOG_W(TAG, "card did not start (%d)", rc);
        power_off();
        s_failed = true;
        s_failed_at = b_millis(NULL);
        return HAL_FS_ENOVOL;
    }
    static const char *const types[] = {"?", "SDSC v1", "SDSC", "SDHC/SDXC"};
    LOG_I(TAG, "%s card, %lu MB, CRC %s", types[s_card.type],
          (unsigned long)(s_card.sectors / 2048), s_card.crc ? "on" : "off");
    s_blk.sectors = s_card.sectors;
    return 0;
}

/* ---- card.h ---------------------------------------------------------------------------- */

void sd_vol_init(void)
{
    port_pin(PIN_SD_PWR, PORT_LOW);
    park_pins();
#if !defined(PDA_SD_NO_DETECT) && !defined(TCA_SD_DET)
    port_pin(PIN_SD_DET, PORT_PULLUP);
#endif
    s_idle = port_timer_new("sd-idle", SD_IDLE_MS, idle_cb);
    port_spin_us(50); /* let the pull-up settle before reading the switch */
    LOG_I(TAG, "%s",
          card_in() ? "microSD card present (mounted on first use)"
                    : "no microSD card; /sd unavailable until one is inserted");
}

bool sd_vol_card_in(void)
{
    return card_in();
}

bool sd_vol_available(void)
{
    if (s_shared || !card_in()) {
        return false;
    }
#ifdef PDA_SD_NO_DETECT
    if (s_failed && b_millis(NULL) - s_failed_at >= SD_RETRY_MS) {
        return true;
    }
#endif
    return !s_failed;
}

int sd_vol_begin(void)
{
    if (s_shared) {
        return HAL_FS_ENOVOL; /* the computer has it */
    }
    if (!card_in()) {
        if (fat_vol_mounted(FAT_VOL_SD) || s_powered) {
            fat_vol_eject(FAT_VOL_SD);
            power_off();
        }
        s_failed = false; /* a new card gets a fresh try */
        return HAL_FS_ENOVOL;
    }
    if (fat_vol_mounted(FAT_VOL_SD)) {
        if (s_idle) {
            port_timer_stop(s_idle);
        }
        return 0;
    }
    if (!sd_vol_available()) {
        return HAL_FS_ENOVOL;
    }
    int rc = card_start();
    if (rc < 0) {
        return rc;
    }
    rc = fat_vol_mount(FAT_VOL_SD, &s_blk);
    if (rc < 0) {
        power_off();
        s_failed = true;
        s_failed_at = b_millis(NULL);
        return rc;
    }
    s_failed = false;
    return 0;
}

void sd_vol_end(void)
{
    if (s_idle && fat_vol_mounted(FAT_VOL_SD) && fat_vol_open_count(FAT_VOL_SD) == 0) {
        port_timer_start(s_idle);
    }
}

void sd_vol_power_off(void)
{
    if (s_idle) {
        port_timer_stop(s_idle);
    }
    fat_vol_unmount(FAT_VOL_SD);
    power_off();
}

int sd_vol_share(bool share)
{
    if (share == s_shared) {
        return 0;
    }
    if (share) {
        if (!card_in()) {
            return HAL_FS_ENOVOL;
        }
        if (s_idle) {
            port_timer_stop(s_idle);
        }
        fat_vol_unmount(FAT_VOL_SD); /* closes handles, writes back */
        s_failed = false;            /* the computer may be about to format it */
        int rc = card_start();
        if (rc < 0) {
            return rc;
        }
        s_shared = true;
        LOG_I(TAG, "card shared over USB");
        return 0;
    }
    s_shared = false;
    if (card_in() && s_powered) {
        sd_sync(&s_card);
    } else {
        fat_vol_eject(FAT_VOL_SD);
        power_off();
    }
    s_failed = false; /* whatever the computer did, try mounting it afresh */
    if (s_idle) {
        port_timer_start(s_idle); /* powers down if nothing mounts it soon */
    }
    LOG_I(TAG, "card back on the device");
    return 0;
}

bool sd_vol_block_io(bool write, uint32_t lba, void *buf, uint32_t count)
{
    if (!s_shared || !card_in() || !s_powered) {
        return false;
    }
    return write ? blk_write(NULL, lba, buf, count) : blk_read(NULL, lba, buf, count);
}

bool sd_vol_block_sync(void)
{
    return s_shared && card_in() && s_powered && sd_sync(&s_card) == SD_OK;
}

uint32_t sd_vol_sectors(void)
{
    return s_shared ? s_card.sectors : 0;
}
