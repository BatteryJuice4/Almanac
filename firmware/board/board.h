/*
 * board.h — RP2350 board support: init, device probing, Pstate sleep.
 * Firmware-only; shared code uses hal.h instead.
 */
#ifndef PDA_BOARD_H
#define PDA_BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- hal_pico.c ---- */
void hal_pico_init(void);
void hal_pico_set_ui_task(void *task); /* TaskHandle_t of the UI loop */
/* PSRAM: found and set up at boot by the SDK (hardware_psram). False / 0 if it did not
 * answer; then the app heap, Lua arena, save area and USB drive are unavailable. */
bool board_psram_ok(void);
size_t board_psram_size(void); /* bytes; 0 if none */

/* ---- board_probe.c ---- */
typedef enum {
    BOARD_DEV_PRESENT,
    BOARD_DEV_MISSING,
    BOARD_DEV_UNDETECTABLE, /* no way to probe (e.g. write-only SPI display) */
    BOARD_DEV_NOT_FITTED,   /* not part of this board revision */
} board_dev_status_t;

typedef struct {
    const char *name;
    board_dev_status_t status;
    const char *note;
} board_dev_t;

/* Probes every peripheral once at boot and logs the result. Returns # missing. */
int board_probe_all(void);

/* NFC (board/nfc_pico.c). Probe: power the chip, read its ID, power it off; true if an
 * ST25R3916B answered. The power manager (Phase 2, hal_power_off) calls sleep_prepare just
 * before Pstate: true means "Wake on NFC tap" is on and the chip is in wake-up mode, so add
 * PIN_NFC_IRQ (active high) as a wake pin; false means the chip is powered off. After a
 * wake it calls after_wake, which posts HAL_NFC_EV_WOKE if the chip saw a tag. */
bool nfc_pico_probe(void);
bool nfc_pico_sleep_prepare(void);
void nfc_pico_after_wake(void);
/* Display power (board/lcd_pico.c): the spec's on/off sequence; false if no panel. */
bool lcd_pico_power(bool on);

/* RTC (board/rtc_pico.c): set up the RV-3032-C7 and read the time; false if it does not
 * answer (the clock then counts from boot). extcomin starts or stops its 1 Hz CLKOUT,
 * the display's EXTCOMIN; false without the chip. */
bool rtc_pico_init(void);
/* The TSC2007 touch controller (board/touch_pico.c): set up, start the pen task. */
bool touch_pico_init(void);
/* Rev 0's TCA8418 (board/keypad_pico.c): buttons, EXP_3V3 switch, status inputs. */
bool keypad_pico_init(void);
/* Sets a TCA8418 output (pins.h TCA_*); false if there is no TCA8418. */
bool board_tca_gpio_write(int pin, bool high);
/* All 18 TCA8418 pin levels, bit n = pin n (pins.h TCA_*); false if there is none. */
bool board_tca_inputs(uint32_t *levels);
/* Whether a status line's changes reach the power task (board/power_pico.c stops
 * listening to a toggling STAT2 when there is no battery). */
bool board_tca_status_events(int pin, bool on);

/* Power (board/power_pico.c): the charger, USB and pad status lines and the battery
 * divider. init starts the power task if the Rev 0 carrier (its TCA8418) is there;
 * inputs_changed is called by the keypad task when a status line changes. */
bool power_pico_init(bool carrier);
void power_pico_inputs_changed(void);
/* An ADC pin (GP40-47) in mV, read with PIN_SENSE_EN on for settle_ms first (the battery
 * divider and the brightness wheel); -1 if not an ADC pin. Blocks; locked. */
int board_sense_mv(int pin, int settle_ms);
/* Front light and brightness wheel (board/light_pico.c): the PWM set up (light off);
 * with the carrier, the wheel task started. */
bool light_pico_init(bool carrier);
bool irda_pico_init(bool carrier); /* the IrDA transceiver, on the carrier */
/* The battery line of the probe results (`status`): a reading in mV, or -1. */
void board_probe_battery(int mv);
bool rtc_pico_extcomin(bool on);

/* Main I2C bus (board/i2c_pico.c), shared and locked. setup (from hal_pico_init) makes the
 * lock; xfer writes tx, then reads rx after a repeated start if nrx > 0; 0 or -1. */
void board_i2c_setup(void);
int board_i2c_xfer(uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx);

/* Access the last probe results (for the console `status` command). */
int board_probe_results(const board_dev_t **out);
const char *board_dev_status_name(board_dev_status_t s);

/* ---- pwr_pstate.c ---- */
void pwr_init(void);
/* Logs whether this boot was a wake from Pstate and if retained SRAM survived. */
void pwr_report_boot(void);
bool pwr_woke_from_pstate(void);
uint32_t pwr_sleep_count(void);
/*
 * Enter Pstate (switched core off, SRAM0 retained) for `ms` milliseconds, then reboot
 * through main(). Does not return on success; returns a PICO_ERROR code otherwise.
 * Stops core 1 and the scheduler; call from a task.
 */
int pwr_pstate_sleep_ms(uint32_t ms);
/* Error code of a Pstate attempt that failed on the previous boot (0 if none); clears it. */
int pwr_take_failed_attempt(void);
/* Turning off (power_off_pico.c): Pstate until one of up to four GPIO levels (powman's
 * PWRUP slots) or the AON timer (alarm_ms from now; 0 = none). Returns only on failure,
 * before anything was stopped. */
typedef struct {
    int npins;
    uint8_t pin[4];
    bool high[4]; /* the level that wakes */
    uint32_t alarm_ms;
} pwr_wake_t;
int pwr_pstate_until(const pwr_wake_t *w);
/* What woke the switched core last: 0 reset, 1-4 PWRUP0-3, 6 the AON timer alarm. */
unsigned pwr_last_wake_source(void);

/* ---- fs_lfs.c: the card for USB mass storage (locked wrappers of sd_vol.h) ---- */
int fs_board_share_card(bool share);
bool fs_board_card_io(bool write, uint32_t lba, void *buf, uint32_t count);
bool fs_board_card_sync(void);
uint32_t fs_board_card_sectors(void);
bool fs_board_card_present(void); /* card-detect switch (no lock, no I/O) */

/* ---- usb_pico.c ---- */
/* Starts the USB device (serial console + mass storage) and its task. */
void usb_pico_start(void);

/* ---- net_pico.c: Wi-Fi is going off, so every connection ends (wifi_pico.c) ---- */
void net_pico_wifi_down(void);

/* ---- wifi_pico.c: creates the Wi-Fi task (the radio stays off) ---- */
void wifi_pico_start(void);
/* Powers the radio off before deep sleep and waits for it; leaves the user's Wi-Fi
 * choice alone, so the OS turns it back on after waking. False if it did not stop. */
bool wifi_pico_sleep_off(void);
/* From a task: waits up to `ms` for a terminal on the serial port. Gives up after
 * 0.5 s if no computer has configured the device (battery or charger only). */
bool usb_pico_wait_terminal(uint32_t ms);

/* ---- console.c ---- */
void console_start(void);

#endif /* PDA_BOARD_H */
