/*
 * exp.h — expansion modules (docs/expansion.md): detection, the ID EEPROM, power, and
 * opening the module's app.
 *
 * The OS passes EVT_EXP from the HAL here. Apps then see EVT_EXP with ctl.id:
 *   EXP_EV_READY    a module was identified (exp_module() describes it)
 *   EXP_EV_REMOVED  it was unplugged (or failed)
 *   HAL_EXP_EV_INT, HAL_EXP_EV_UART  passed on while a module is ready
 * A module with EXP_FLAG_APP_POWER is powered only while its app runs: EXP_EV_READY comes
 * again each time it is powered for the app (the module starts afresh then).
 */
#ifndef PDA_OS_EXP_H
#define PDA_OS_EXP_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"

enum { EXP_EV_READY = 100, EXP_EV_REMOVED };

#define EXP_FLAG_UART      0x01u
#define EXP_FLAG_SPI       0x02u
#define EXP_FLAG_INT       0x04u
#define EXP_FLAG_OPEN      0x08u /* open its app when plugged in */
#define EXP_FLAG_APP_POWER 0x10u /* power it only while its app runs */

#define EXP_VENDOR_PICO_PDA  0x0001
#define EXP_VENDOR_TEST      0xFFFF
#define EXP_PRODUCT_MESH     0x0001
#define EXP_PRODUCT_CAMERA   0x0002 /* Camera module (os/camera.h, docs/camera.md) */
#define EXP_PRODUCT_GPS      0x0003 /* GPS module (os/gps.h, docs/gps.md) */
#define EXP_PRODUCT_ENV      0x0004 /* Environment Sensor (os/envsense.h) */
#define EXP_PRODUCT_KEYBOARD 0x0005 /* Keyboard sled (os/kbd.h, docs/keyboard.md) */
#define EXP_PRODUCT_AUDIO    0x0006 /* Audio module (os/audio.h, docs/audio.md) */
#define EXP_PRODUCT_THERMAL  0x0007 /* Thermal camera (os/thermal.h, docs/thermal.md) */
#define EXP_PRODUCT_FINGERPRINT 0x0008 /* Fingerprint reader (os/fprint.h, docs/fingerprint.md) */
#define EXP_PRODUCT_MAKER    0x0009 /* Maker / lab module: its UART is the Terminal's Serial */
#define EXP_PRODUCT_CELLULAR 0x000A /* Cellular modem, SMS (os/cell.h, docs/cellular.md) */
#define EXP_PRODUCT_RADIO    0x000B /* FM / AM radio, an Si4735 on the I2C (os/radio.h, docs/radio.md) */

typedef struct {
    uint8_t flags;
    uint16_t vendor, product;
    uint8_t revision;
    uint16_t max_ma;
    uint32_t baud;
    char app[17];
    char name[33];
} exp_module_t;

/* Parses a 256-byte ID EEPROM image. False if it is not a valid layout-1 image. */
bool exp_parse_id(const uint8_t *img, int len, exp_module_t *out);
/* Builds an image (tools and tests). */
void exp_build_id(const exp_module_t *m, uint8_t img[256]);
/* The module-specific bytes of the ID (laid out by the module's maker, e.g. the Maker
 * module's calibration, docs/maker.md). */
#define EXP_ID_DATA_OFFSET 66
#define EXP_ID_DATA_SIZE   186
/* Puts n bytes there (the rest zero) and updates the image's CRC. */
void exp_id_set_data(uint8_t img[256], const uint8_t *data, int n);
/* The ready module's module-specific bytes (EXP_ID_DATA_SIZE), or NULL. */
const uint8_t *exp_id_data(void);

typedef enum {
    EXP_NONE,    /* nothing plugged in */
    EXP_UNKNOWN, /* plugged in, but its EEPROM could not be read or is not valid */
    EXP_READY,   /* identified and powered */
} exp_state_t;

void exp_init(void); /* at boot: a module may already be in */
/* Setting (bool, off by default): a module that is in when the device starts or wakes from
 * off opens its app (EXP_FLAG_OPEN) as a new one would; off, the app the user had comes back. */
#define EXP_OPEN_ON_WAKE "exp.open_on_wake"
/* A module found at boot is identified when the first app's loop gets to it; this does it
 * now (an alarm that wakes the device and wants the Radio module, os/alarm.c). */
void exp_settle(void);
exp_state_t exp_state(void);
const exp_module_t *exp_module(void); /* NULL unless EXP_READY */
/* True while EXP_3V3 is on for a ready module (always, unless EXP_FLAG_APP_POWER and its
 * app is not running). */
bool exp_powered(void);

/* From the OS: an app is about to start / has stopped (its short name or package id).
 * They power a module with EXP_FLAG_APP_POWER on and off with its app. */
void exp_app_starting(const char *app);
void exp_app_stopped(const char *app);
/* An OS service keeps a module with EXP_FLAG_APP_POWER on while its app is closed (the
 * GPS recording a track, an app asking for the location). EXP_EV_READY is posted when
 * this powers it on. */
void exp_keep_on(bool on);
/* Before exp_init(): a service that keeps its module on while the device is off (the
 * cellular modem, waiting for texts) asks for it here, so the OS starting again after a
 * wake does not cut the module's power first (exp_init); as exp_keep_on(on) after that. */
void exp_keep_on_from_boot(bool on);
/* Airplane mode turned on or off (os/air.h): a module that sends loses or gets its power. */
void exp_air_changed(void);
/* The running app talks to the module itself (pda_module_*): keeps a module with
 * EXP_FLAG_APP_POWER on until exp_app_hold(false) (pda_rt_end). EXP_EV_READY is posted
 * when this powers it on. */
void exp_app_hold(bool on);

/* One I2C transaction with a chip on the ready module (hal_exp_i2c). Refuses the PDA's own
 * addresses on the shared bus and the module's ID EEPROM. Returns 0, or < 0. */
int exp_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx);
/* True for the addresses exp_i2c() refuses (the PDA's chips, the ID EEPROM). */
bool exp_i2c_reserved(uint8_t addr);

/* The OS passes EVT_EXP here first; true if it was used up (not for the app). */
bool exp_handle(const evt_t *e);

#endif
