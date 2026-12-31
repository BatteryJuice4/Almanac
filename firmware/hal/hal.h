/*
 * hal.h — hardware abstraction layer used by all shared code (os/, ui/, apps/, lua/).
 *
 * Who implements it: on a device, the files its parts bring (firmware/drivers/), those of
 * its chip (firmware/port/<chip>/) and those every chip shares (firmware/port/common/), all on
 * top of the chip's interface hal/port.h; what a device doesn't have comes from hal/absent/.
 * docs/porting.md explains it. In the simulator: sim/hal_sim.c and its neighbours.
 *
 * Shared code includes only this header (never Pico SDK or SDL headers).
 *
 * When this file or hal/port.h changes so that a port has work to do, HAL_VERSION
 * (hal/port.h) goes up and docs/porting.md "HAL versions" says what to do.
 */
#ifndef PDA_HAL_H
#define PDA_HAL_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pda.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- What this device has (docs/porting.md) ---------------------------------------------- */
/*
 * Two kinds of built-in parts, both by the features (PDA_FEAT_*) they bring:
 *   hal_features()  parts with HAL functions of their own (the display's color, touch,
 *                   Wi-Fi, NFC, the remote control...): the set of those this device has.
 *   hal_part()      parts that talk over a serial port or I2C and are driven by an OS
 *                   service, just as the expansion module of the same kind would be: a GPS
 *                   receiver (NMEA), a modem (AT commands), a fingerprint reader, or a part
 *                   the port itself drives while speaking the module's protocol (the camera
 *                   and audio links: modules/camera/src, modules/audio/src can be reused).
 * A device without any has hal_part_count() 0. os/part.c chooses between them and a module.
 * Their news is EVT_PART with HAL_EXP_EV_UART or HAL_EXP_EV_INT as ctl.id and the part's
 * index as ctl.value, under the rules of the expansion connector's (below).
 */
#define HAL_FEAT(f) (1u << (f))
uint32_t hal_features(void);

typedef struct {
    const char *name;  /* shown to the user: "GPS" */
    uint32_t features; /* HAL_FEAT(PDA_FEAT_*) bits */
    uint8_t flags;     /* EXP_FLAG_* (os/exp.h): EXP_FLAG_APP_POWER as for a module */
    uint32_t baud;     /* its UART's speed; 0: no UART */
    const char *app;   /* with EXP_FLAG_APP_POWER: the app it is powered for, or NULL */
} hal_part_t;

int hal_part_count(void); /* 32 at most */
const hal_part_t *hal_part(int i);
void hal_part_power(int i, bool on); /* returns once it may be talked to */
bool hal_part_uart_open(int i, uint32_t baud);
void hal_part_uart_close(int i);
int hal_part_uart_write(int i, const uint8_t *data, int len);
int hal_part_uart_read(int i, uint8_t *buf, int cap);
int hal_part_i2c(int i, uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx);

/* ---- Display --------------------------------------------------------------------------- */

/*
 * The panel, always described in the device's portrait orientation. Several panels are
 * supported (docs/display.md); the board (or the simulator's --panel) picks one, and the
 * UI sizes itself from hal_lcd_info() at start-up. HAL_LCD_MAX_* bound the framebuffer
 * that is reserved for it; a board with a bigger panel raises them.
 */
#ifndef HAL_LCD_MAX_WIDTH
#define HAL_LCD_MAX_WIDTH  240
#define HAL_LCD_MAX_HEIGHT 400
#endif

typedef struct {
    const char *name; /* "jdi027", "ls044", ... */
    int16_t width;    /* pixels, portrait */
    int16_t height;
    uint16_t pitch_um; /* pixel pitch in micrometres (sizes for touch targets, fonts) */
    bool color;        /* false: black and white only (the Color setting is hidden) */
    /* The panel is on its side (its own lines run down the screen), so every changed row
     * touches them all: the OS sends one range with all changes instead of one for each. */
    bool turned;
} hal_lcd_info_t;

/* The panel this device has. Never NULL; valid before hal_lcd_init(). */
const hal_lcd_info_t *hal_lcd_info(void);

typedef enum {
    HAL_LCD_MODE_MONO = 0, /* black/white only */
    HAL_LCD_MODE_COLOR = 1 /* 8 panel colors */
} hal_lcd_mode_t;

/* Returns false if the display is absent; callers must keep working without it. */
bool hal_lcd_init(void);
bool hal_lcd_present(void);
void hal_lcd_set_mode(hal_lcd_mode_t mode);

/*
 * Push rows [y0, y1] (inclusive) of a 4-bit-per-pixel palette framebuffer to the panel.
 * Pixel x of row y lives in byte (y * width + x) / 2 (width from hal_lcd_info()); even x in the low
 * nibble. Each nibble is a ui_color_t (see ui/color.h). The driver applies the mono mapping.
 * `fb` is drawn on again as soon as this returns; the picture itself may still be on its way
 * (a good driver copies what it sends, and waits only for the picture before).
 */
void hal_lcd_flush(const uint8_t *fb, int y0, int y1);

/* ---- Keys ------------------------------------------------------------------------------ */
/*
 * What the device is worked with besides a pen. With HAL_KEYPAD_PHONE the OS leaves out the
 * writing area, draws a status line and the soft keys' names, and turns the keys of
 * evt_key_t's phone part into what apps know (os/keypad.h, docs/phone.md).
 */
typedef enum { HAL_KEYPAD_NONE = 0, HAL_KEYPAD_PHONE } hal_keypad_t;
hal_keypad_t hal_keypad(void);

/* A phone's small outer screen: black and white. False: there is none. */
bool hal_lid_info(int *width, int *height);
/* True while the phone is closed. KEY_LID goes down as it closes and up as it opens. */
bool hal_lid_closed(void);
/* The whole picture, 4 bits a pixel as hal_lcd_flush's. On e-paper a partial update: quick, but
 * it leaves faint ghosts until the next hal_lid_refresh. */
void hal_lid_flush(const uint8_t *px);
/* The lid screen's kind (docs/phone.md "The lid screen"): a memory LCD (blank without power) or
 * e-paper (keeps its picture without power, slow to change, needs a full refresh now and then). */
typedef enum { HAL_LID_MEMORY = 0, HAL_LID_EPAPER } hal_lid_kind_t;
hal_lid_kind_t hal_lid_kind(void);
/* The whole picture with a full refresh: e-paper flashes for a second or two and loses its
 * ghosts; a memory LCD just shows it (hal_lid_flush). */
void hal_lid_refresh(const uint8_t *px);
/* The lid screen's own front light (front-lit e-paper; part lid_light_pwm): 0 (off, its supply
 * cut) to 100. hal_lid_light_present() false: there is none and hal_lid_light does nothing. */
bool hal_lid_light_present(void);
void hal_lid_light(int pct);

/* ---- Touch ----------------------------------------------------------------------------- */
/*
 * A resistive panel reports raw readings (0..HAL_TOUCH_RAW_MAX on each axis) that the HAL
 * maps to pixels with a calibration before posting pen events. os/touchcal.c keeps the
 * calibration in settings and hands it over at start-up; the Digitizer screen makes one.
 */
#define HAL_TOUCH_RAW_MAX 4095

/* True if pen positions need a calibration (a resistive panel). The simulator: false. */
bool hal_touch_needs_cal(void);
/* While on, pen events carry raw readings instead of pixels (for the Digitizer screen). */
void hal_touch_raw(bool on);
/* Sets the mapping from three raw readings to the pixels they were taken at, as
 * {x0, y0, x1, y1, x2, y2}. False (and the old mapping kept) if the points are in a line. */
bool hal_touch_set_cal(const int32_t raw[6], const int32_t px[6]);

/* ---- Time ------------------------------------------------------------------------------ */

/* Monotonic milliseconds since boot. */
uint64_t hal_time_ms(void);
/* Waits at least `us` microseconds, for the short gaps a chip needs between a command and
 * its answer (at most a few ms; anything longer uses a timer). */
void hal_delay_us(unsigned us);
/* Restarts the device now, as a reset does (Settings: Restart, safe mode). The OS has saved
 * what it must first. In port/common for every chip (port_restart). */
void hal_restart(void);
/* ---- Firmware updates over Wi-Fi (os/fwupd.c, docs/firmware-update.md) ------------------
 * The new version goes into the slot the firmware isn't running from and is started once on
 * trial: if hal_fw_keep() isn't called soon, the device goes back to the old one by itself.
 * In port/common (port_fw_*, hal/port.h); the simulator's in sim/fw_sim.c. */
typedef struct {
    const char *version; /* this firmware, for people ("git describe") */
    uint32_t build;      /* higher in every newer firmware */
    const char *device;  /* the update images that fit it: "rev0-8" (device, PSRAM layout) */
} hal_fw_id_t;
void hal_fw_id(hal_fw_id_t *id);
uint32_t hal_fw_slot(void); /* the other slot's bytes; 0: no second slot, updates over USB only */
bool hal_fw_trial(void);    /* this start is a new version's trial */
bool hal_fw_erase(uint32_t off, uint32_t n);                 /* whole 4 KB sectors */
bool hal_fw_write(uint32_t off, const void *buf, uint32_t n); /* whole 256-byte pages */
void hal_fw_read(uint32_t off, void *buf, uint32_t n);
bool hal_fw_start(void); /* restarts into the new version (the OS has saved what it must);
                          * false if it can't (true in the simulator, which restarts later) */
bool hal_fw_keep(void);  /* the trial went well: the new version stays */
#define HAL_FW_SECTOR 4096u
#define HAL_FW_PAGE   256u

/* How long after the start the button parts may take to report a button held while the
 * device started (their first look): safe mode waits that long for the Up button. 0 where
 * buttons are known at once (the simulator). */
int hal_keys_settle_ms(void);

/* Wall-clock time, seconds since 1970-01-01 00:00:00 UTC (os/tz.c gives local time). */
int64_t hal_rtc_get(void);
void hal_rtc_set(int64_t seconds);

/*
 * Programs the RTC alarm so the device wakes at `seconds` (same clock as hal_rtc_get);
 * seconds < 0 disables it. One alarm only: the OS keeps the earliest pending one here.
 * The OS also wakes itself by timeout, so platforms without an alarm may ignore this.
 */
void hal_rtc_set_alarm(int64_t seconds);

/* ---- Storage --------------------------------------------------------------------------- */

/*
 * Files on two volumes, addressed by absolute paths:
 *   /flash/...  internal flash, system files only (LittleFS on the device; a folder in
 *               the simulator): OS settings
 *   /sd/...     microSD card (FAT/exFAT; may be absent or removed): the user's data and
 *               installed apps (os/fs.h). Unmounted while USB sync shares the card.
 * Functions return >= 0 on success and a negative HAL_FS_E* code on failure.
 * hal_fs_rename() replaces an existing target, which is how the OS makes writes survive
 * power loss (write a temporary file, then rename it over the old one): atomically on
 * /flash; on the card a cut can leave the new file as "<target>#", which the next
 * open or stat of <target> puts in place (drivers/fat_vol.h).
 * Implementations allocate nothing: handles come from small fixed pools.
 */
#define HAL_FS_NAME_MAX 64 /* longest file name, including the NUL */
#define HAL_FS_PATH_MAX 128

enum {
    HAL_FS_EIO = -1,    /* device error */
    HAL_FS_ENOENT = -2, /* no such file or directory */
    HAL_FS_EEXIST = -3, /* already exists */
    HAL_FS_ENOSPC = -4, /* volume full */
    HAL_FS_EINVAL = -5, /* bad path or argument */
    HAL_FS_EMFILE = -6, /* no free handle */
    HAL_FS_ENOVOL = -7, /* volume not mounted (no card) */
};

#define HAL_FS_READ  0x1u /* open an existing file for reading */
#define HAL_FS_WRITE 0x2u /* create or truncate, then write */
/* With HAL_FS_WRITE: create if missing, keep the contents and write at the end (logs).
 * Not crash-safe like fs_writer_t: a cut during the write can lose the new tail. */
#define HAL_FS_APPEND 0x4u
/* With HAL_FS_WRITE: open an existing file to change it in place (HAL_FS_ENOENT if it is
 * missing): contents kept, position 0; hal_fs_seek() moves within it, writes overwrite
 * and may extend it at the end. For headers that hold a size, like a WAV file's
 * (os/wav.c). Not crash-safe either. */
#define HAL_FS_UPDATE 0x8u

typedef struct {
    char name[HAL_FS_NAME_MAX];
    bool is_dir;
    uint32_t size;
    uint32_t mtime; /* last change, seconds since 1970 UTC; 0 if unknown */
} hal_fs_entry_t;

/* Mounts both volumes (formatting internal flash if it holds no file system). */
void hal_fs_init(void);
/* "/flash" or "/sd". */
bool hal_fs_mounted(const char *volume);

int hal_fs_open(const char *path, unsigned mode);
int hal_fs_read(int fd, void *buf, int len);
int hal_fs_write(int fd, const void *buf, int len);
int hal_fs_close(int fd);            /* also reports a failed final write */
/* Moves a file opened for reading (or HAL_FS_UPDATE) to byte `offset` from the start
 * (clamped to its end).
 * Returns the new offset or an error. */
int32_t hal_fs_seek(int fd, uint32_t offset);
int hal_fs_remove(const char *path); /* files and empty directories */
/* Cuts a closed file to `size` bytes (never grows it). For logs that keep a fixed tail,
 * like a GPX track's closing tags. Not crash-safe: a cut may leave either length. */
int hal_fs_truncate(const char *path, uint32_t size);
int hal_fs_rename(const char *from, const char *to);
/* A volume's size and free space in KB ("/sd"). 0 or an error. The first call after a card
 * goes in may have to count, which takes a second or two on a big one. */
int hal_fs_space(const char *volume, uint32_t *total_kb, uint32_t *free_kb);
int hal_fs_mkdir(const char *path); /* HAL_FS_EEXIST if it is already there */
int hal_fs_stat(const char *path, hal_fs_entry_t *out);

/* Directory listing; "." and ".." are never returned. Order is unspecified. */
int hal_fs_dir_open(const char *path);
int hal_fs_dir_read(int dh, hal_fs_entry_t *out); /* 1 = entry, 0 = end */
void hal_fs_dir_close(int dh);

/* ---- USB sync -------------------------------------------------------------------------- */

/*
 * The USB port shows the microSD card to a PC as a drive. The HAL posts EVT_USB with
 * ctl.value:
 *   HAL_USB_HOST     a computer configured the device (a charger alone never does)
 *   HAL_USB_EJECTED  the computer ejected the drive
 *   HAL_USB_GONE     the cable was unplugged or the computer let go
 */
enum { HAL_USB_GONE = 0, HAL_USB_HOST = 1, HAL_USB_EJECTED = 2 };

bool hal_usb_host_present(void);
/*
 * share = true: unmounts the card (every /sd call then fails with HAL_FS_ENOVOL) and lets
 * the computer see it as a drive. share = false: hides the drive again; the next /sd
 * call mounts the card afresh, seeing what the computer changed. False if there is no
 * usable card to share.
 */
bool hal_usb_share_card(bool share);

/* ---- Infrared -------------------------------------------------------------------------- */

/*
 * A consumer-IR code as alternating mark (carrier on) and space (off) times in
 * microseconds, starting with a mark. Codes are sent on `carrier` Hz (usually 38000).
 */
#define HAL_IR_MAX 300 /* marks + spaces: enough for long air-conditioner frames */
typedef struct {
    uint32_t carrier;
    uint16_t count;
    uint16_t us[HAL_IR_MAX];
} hal_ir_code_t;

/* Starts sending `code` (copied) and returns at once. False if a send is still running,
 * or the code is empty. The LED is off between codes. */
bool hal_ir_send(const hal_ir_code_t *code);
bool hal_ir_busy(void);
/*
 * Learning: on = true powers the receiver and waits for one code; when it has one (a gap
 * of HAL_IR_GAP_US ends it) the HAL posts EVT_IR with ctl.value = its count of marks and
 * spaces, then waits for the next. on = false stops and powers the receiver off.
 * hal_ir_learned() copies the last code; its carrier is the receiver's (38 kHz; the
 * demodulating receiver cannot measure it). Returns its count (0: none).
 */
#define HAL_IR_GAP_US 30000
void hal_ir_learn(bool on);
int hal_ir_learned(hal_ir_code_t *out);

/* ---- IrDA (beaming between Almanacs over infrared; os/irbeam.h) ------------------------ */

/*
 * IrDA SIR at HAL_IRDA_BAUD through a TFDU4101-class transceiver (pins.h PIN_IRDA_*), half
 * duplex. Separate from the 38 kHz remote-control IR above: SIR's 1.6 µs pulses are not
 * a carrier. The HAL moves bytes; os/irlink.c frames them.
 * hal_irda_power(true) wakes the transceiver and receives: bytes arriving post EVT_IRDA
 * (once, until hal_irda_read() takes them). Bytes sent are not received back.
 */
#define HAL_IRDA_BAUD     115200
#define HAL_IRDA_BEAM_MAX (256 * 1024) /* the beam buffer, bytes (PSRAM on the device) */
bool hal_irda_present(void);
void hal_irda_power(bool on); /* off: shut down, under 1 µA */
/* Sends len bytes and returns at once (they are copied). False if off, or a send is
 * still running and there is no room. */
bool hal_irda_send(const uint8_t *data, int len);
/* The bytes received since the last call (up to cap). */
int hal_irda_read(uint8_t *out, int cap);
/* The beam buffer (HAL_IRDA_BEAM_MAX bytes; PSRAM on the device), or NULL if none. */
uint8_t *hal_irda_buffer(void);

/* ---- NFC (13.56 MHz; ST25R3916B on the board) -------------------------------------------- */

/*
 * Low level on purpose: the HAL powers the chip, finds and selects a tag (anticollision
 * included), and moves frames; os/nfc_*.c knows the tag types. Frames are bytes without
 * their CRC when HAL_NFC_CRC is given (the HAL adds and checks it). Bit counts allow the
 * short frames some tags use (a 4-bit ACK). HAL_NFC_RAW: no parity is added or checked;
 * the caller's bits include a parity bit after every 8 data bits (MIFARE Classic's
 * encrypted parity), and tx and rx hold ONE BIT PER BYTE (0 or 1, in the order sent), so
 * rx_cap counts bits. HAL_NFC_NO_RX_CRC (with HAL_NFC_CRC): the frame goes with a CRC but
 * the answer has none, so none is checked or taken off (MIFARE Classic's AUTH, answered
 * by a bare 4-byte nonce).
 */
enum { HAL_NFC_A = 1, HAL_NFC_B = 2, HAL_NFC_F = 4, HAL_NFC_V = 8 };
enum { HAL_NFC_CRC = 1, HAL_NFC_RAW = 2, HAL_NFC_NO_RX_CRC = 4 };
enum {
    HAL_NFC_E_TIMEOUT = -1, /* no answer (no tag, or it did not reply) */
    HAL_NFC_E_CRC = -2,     /* an answer with a bad CRC or parity */
    HAL_NFC_E_PROTO = -3,   /* a malformed answer, or too long for the buffer */
    HAL_NFC_E_NOCHIP = -4,  /* no NFC chip on this board */
};

/* A tag (or, for listening, what the device answers as). */
typedef struct {
    uint8_t tech;     /* HAL_NFC_* */
    uint8_t uid_len;  /* A: 4, 7 or 10; B: 4 (PUPI); F: 8 (IDm); V: 8 */
    uint8_t uid[10];
    uint8_t atqa[2];  /* A: as received (LSB first) */
    uint8_t sak;      /* A */
    uint8_t pmm[8];   /* F */
    uint8_t sys[2];   /* F: system code */
} hal_nfc_target_t;

bool hal_nfc_present(void);
/* One look for a tag of the given techs (HAL_NFC_* bits), field on: 1 and *out if one
 * was found and selected (the field stays on), 0 if none, or HAL_NFC_E_*. Takes a few
 * tens of ms. Call it from a timer, not in a loop. */
int hal_nfc_poll(unsigned techs, hal_nfc_target_t *out);
/* Sends a frame to the selected tag and waits up to timeout_ms for its answer. Returns
 * the answer's length in bits (0: none expected and none came) or HAL_NFC_E_*. */
int hal_nfc_transceive(const uint8_t *tx, int tx_bits, uint8_t *rx, int rx_cap, unsigned flags,
                       int timeout_ms);

/*
 * Acting as a tag. The chip answers a reader's anticollision as `as` (NFC-A or NFC-F),
 * then hands every frame the reader sends to `fn`, from the NFC driver's own context (not
 * the UI's): `fn` writes its answer into tx (at most tx_cap bytes) and returns its length
 * in bits (0: no answer), setting *flags (HAL_NFC_CRC...) for the answer; *flags holds
 * the received frame's on entry. A negative return means "halted": the chip goes back to
 * waiting for a reader. Each time a reader selects us, `fn` is first called with rx_bits
 * 0 (start the protocol over; no answer). `fn` must answer within about a millisecond: no allocation, no
 * blocking, no UI. False if the chip cannot act as this tag. Whether the chip can use
 * the given ID is to be confirmed on the ST25R3916B (otherwise it answers with its own).
 */
typedef int (*hal_nfc_responder_t)(void *ctx, const uint8_t *rx, int rx_bits, uint8_t *tx,
                                   int tx_cap, unsigned *flags);
/* `as` must have a 4- or 7-byte UID (nfc_emu_target() makes one); false otherwise. */
bool hal_nfc_listen(const hal_nfc_target_t *as, hal_nfc_responder_t fn, void *ctx);

/* Field off, listening stopped, chip powered down (or left in wake-up mode at power off
 * if hal_nfc_set_wake(true)). */
void hal_nfc_off(void);

/* While the device is off (hal_power_off), keep the chip looking for a tag or phone at
 * low power and wake the device when one comes near ("Wake on NFC tap"). */
void hal_nfc_set_wake(bool on);

/* EVT_NFC ctl.id values. */
enum {
    HAL_NFC_EV_FIELD = 1, /* listening: a reader's field came (ctl.value 1) or went (0) */
    HAL_NFC_EV_SELECTED,  /* listening: a reader selected us (what it did: ask the
                             responder's owner when the field goes) */
    HAL_NFC_EV_WOKE,      /* posted once after a wake from a tap (hal_nfc_set_wake) */
};

/* ---- Wi-Fi ----------------------------------------------------------------------------- */

/*
 * The radio is powered only between hal_wifi_on() and hal_wifi_off(); the user's On/Off
 * choice is kept by os/net.c, and deep sleep turns the radio off without changing it
 * (the board's sleep code; waking from deep sleep restarts the OS, which turns it back
 * on). Every call returns at once; the work happens in the background and results arrive as
 * EVT_WIFI with ctl.id = HAL_WIFI_EV_* and ctl.value: HAL_WIFI_EV_STATE    the new state
 * (HAL_WIFI_OFF ... HAL_WIFI_CONNECTED) HAL_WIFI_EV_SCAN     scan finished; value = networks found
 * (hal_wifi_networks()) HAL_WIFI_EV_CONNECT  connect finished; value = HAL_WIFI_OK or HAL_WIFI_E_*
 *   HAL_WIFI_EV_TIME     time request finished; value = HAL_WIFI_OK (hal_wifi_time()) or an
 *                        error
 * Calls that do not fit the current state (scan while off, ...) are ignored.
 *
 * A lost connection (out of range, router restarted) drops to HAL_WIFI_READY, and the HAL
 * then rejoins the same network by itself, retrying 30 s, 60 s, ... up to every 5 min,
 * until hal_wifi_disconnect(), another hal_wifi_connect() or hal_wifi_off().
 */
enum {
    HAL_WIFI_OFF = 0,
    HAL_WIFI_STARTING, /* powering up, loading the radio firmware */
    HAL_WIFI_READY,    /* on, not connected */
    HAL_WIFI_SCANNING,
    HAL_WIFI_CONNECTING, /* joining and getting an address */
    HAL_WIFI_CONNECTED,
};
enum { HAL_WIFI_EV_STATE = 1, HAL_WIFI_EV_SCAN, HAL_WIFI_EV_CONNECT, HAL_WIFI_EV_TIME };
enum {
    HAL_WIFI_OK = 0,
    HAL_WIFI_E_NOT_FOUND = -1, /* no network by that name */
    HAL_WIFI_E_AUTH = -2,      /* wrong password */
    HAL_WIFI_E_FAILED = -3,    /* anything else (no address, timeout, no answer) */
    HAL_WIFI_E_NO_RADIO = -4,  /* the radio did not start */
};
#define HAL_WIFI_SSID_MAX 32
#define HAL_WIFI_PASS_MAX 63
#define HAL_WIFI_SCAN_MAX 16
typedef struct {
    char ssid[HAL_WIFI_SSID_MAX + 1];
    int16_t rssi; /* dBm */
    bool secure;
} hal_wifi_net_t;

void hal_wifi_on(void);
void hal_wifi_off(void); /* leaves the network first; the radio is then unpowered */
int hal_wifi_state(void);
void hal_wifi_scan(void);
/* The last scan's networks, strongest first, one entry per name. Returns the count. */
int hal_wifi_networks(hal_wifi_net_t *out, int cap);
/* Joins `ssid`; an empty password joins an open network, otherwise WPA/WPA2. */
void hal_wifi_connect(const char *ssid, const char *password);
void hal_wifi_disconnect(void);
/* The network being joined or joined; false when there is none. */
bool hal_wifi_ssid(char *out, int cap);
/* "192.168.1.23" while connected; false otherwise. */
bool hal_wifi_address(char *out, int cap);
/* Asks an internet time server (SNTP, pool.ntp.org) for the time. Connected only. */
void hal_wifi_get_time(void);
/* UTC seconds from the last successful time request. */
int64_t hal_wifi_time(void);

/* ---- Network connections (TCP, TLS) ------------------------------------------------------ */

/*
 * Connections to internet servers over Wi-Fi, with or without TLS (docs/mail.md
 * "Connections"). At most HAL_NET_MAX at once. Every call returns at once; news arrives as
 * EVT_NET with ctl.id = HAL_NET_EV_* | (handle << 8) and ctl.value:
 *   HAL_NET_EV_OPEN    connected (and the TLS handshake done): HAL_NET_OK or HAL_NET_E_*
 *   HAL_NET_EV_DATA    bytes arrived; posted again only after hal_net_read() has emptied
 *                      the receive buffer
 *   HAL_NET_EV_SENT    the send buffer has room again after a short hal_net_write()
 *   HAL_NET_EV_TLS     hal_net_starttls() finished: HAL_NET_OK or HAL_NET_E_*
 *   HAL_NET_EV_CLOSED  the connection ended (the server closed it, or an error): 0 or
 *                      HAL_NET_E_*; bytes still buffered can be read, then hal_net_close()
 * TLS always checks the server's certificate against the trusted roots and the host name;
 * there is no way to skip it. Connecting needs Wi-Fi (HAL_NET_E_NO_NET otherwise).
 */
enum {
    HAL_NET_EV_OPEN = 1,
    HAL_NET_EV_DATA,
    HAL_NET_EV_SENT,
    HAL_NET_EV_TLS,
    HAL_NET_EV_CLOSED,
    HAL_NET_EV_ACCEPT, /* HAL_VERSION 7: a connection came in on the port hal_net_listen() opened;
                          the id's handle is the new connection's, already open */
};
#define HAL_NET_EV(id)     ((id) & 0xFF)
#define HAL_NET_HANDLE(id) ((int)((id) >> 8))
enum {
    HAL_NET_OK = 0,
    HAL_NET_E_NO_NET = -1,    /* no Wi-Fi connection */
    HAL_NET_E_DNS = -2,       /* the host name wasn't found */
    HAL_NET_E_CONNECT = -3,   /* refused or unreachable */
    HAL_NET_E_TIMEOUT = -4,   /* no answer */
    HAL_NET_E_TLS = -5,       /* the TLS handshake failed */
    HAL_NET_E_CERT = -6,      /* the certificate isn't from a trusted authority */
    HAL_NET_E_CERT_NAME = -7, /* the certificate is for another host name */
    HAL_NET_E_CERT_DATE = -8, /* expired or not valid yet (or the clock is wrong) */
    HAL_NET_E_CLOSED = -9,    /* the connection broke */
    HAL_NET_E_BUSY = -10,     /* no free connection */
    HAL_NET_E_MEM = -11,      /* out of memory */
};
#define HAL_NET_MAX  3 /* 2 before HAL_VERSION 7: one more for a computer syncing */
/* Handles are below HAL_NET_HANDLES and not reused at once, so events still queued for a
 * closed connection never look like the next one's. */
#define HAL_NET_HANDLES 256
#define HAL_NET_TLS  0x1u /* TLS from the start */
/* With HAL_NET_TLS: any certificate is accepted, and the caller checks it itself with
 * hal_net_cert() (Gemini's "trust on first use", os/appnet.c; 2026-12-09). */
#define HAL_NET_TLS_ANY  0x2u
#define HAL_NET_HOST_MAX 64

/* Starts connecting. Returns a handle (>= 0) or HAL_NET_E_*. */
int hal_net_open(const char *host, uint16_t port, unsigned flags);
/* Switches a plain connection to TLS (after the protocol's STARTTLS). 0 or HAL_NET_E_*. */
int hal_net_starttls(int h);
/* Queues bytes to send. Returns how many were taken (fewer than len when the buffer is
 * full: wait for HAL_NET_EV_SENT), or HAL_NET_E_*. */
int hal_net_write(int h, const void *data, int len);
/* Takes received bytes. Returns how many (0: none yet), or HAL_NET_E_CLOSED once the
 * connection has ended and nothing is left. */
int hal_net_read(int h, void *buf, int cap);
/* Ends the connection (if open) and frees the handle. No more events come for it. */
void hal_net_close(int h);
/* After the TLS handshake: the SHA-256 of the server's certificate (its DER) into hash,
 * and whether it chains to a trusted root, names the host and is in date. 0, or
 * HAL_NET_E_CLOSED (no such connection) / HAL_NET_E_TLS (no handshake yet). */
int hal_net_cert(int h, uint8_t hash[32], bool *trusted);

/*
 * Listening (HAL_VERSION 7; PDA Link over Wi-Fi, os/linknet.c): one TCP port on the local
 * network. Each connection that comes in takes a free handle and posts HAL_NET_EV_ACCEPT with
 * it; it is then used like an opened one. With no free handle it is refused. Listening ends
 * when Wi-Fi does; listen again after it reconnects. hal_net_peer() gives an accepted
 * connection's far end ("192.168.1.30"). hal_net_advertise() announces the port on the local
 * network by multicast DNS (DNS-SD, RFC 6762/6763): `name` as the instance ("Ray's Almanac"),
 * `service` as "_almanac-link._tcp", with TXT items "key=value" (NUL-separated, ending in an
 * empty one); NULL name stops. A port without it does nothing (computers type the address).
 */
int hal_net_listen(uint16_t port); /* HAL_NET_OK or HAL_NET_E_* */
void hal_net_unlisten(void);
bool hal_net_peer(int h, char *out, int cap);
void hal_net_advertise(const char *name, const char *service, uint16_t port, const char *txt);

/* ---- Expansion connector --------------------------------------------------------------- */

/*
 * docs/expansion.md. The HAL posts EVT_EXP with ctl.id:
 *   HAL_EXP_EV_DETECT  the detect pin changed (value 1 = a module is in); may repeat while
 *                      the contacts bounce: read hal_exp_present() for the settled state
 *   HAL_EXP_EV_INT     the module pulled EXP_INT low
 *   HAL_EXP_EV_UART    bytes arrived (posted again only after hal_exp_uart_read() has
 *                      emptied the buffer)
 * os/exp.c handles them and tells apps with EXP_EV_* events.
 */
enum { HAL_EXP_EV_DETECT = 1, HAL_EXP_EV_INT, HAL_EXP_EV_UART };
#define HAL_EXP_ID_SIZE 256  /* the 24AA02 */
#define HAL_EXP_UART_RX 1024 /* bytes buffered between reads */

bool hal_exp_present(void); /* the detect pin: a module is plugged in */
/* EXP_3V3 on (returns once it has settled, ~10 ms) or off. Off also turns the UART off and
 * leaves every signal pin the PDA drives high-impedance. */
void hal_exp_power(bool on);
/* Reads the ID EEPROM from offset 0 into buf. Returns the bytes read, or < 0 (no answer). */
int hal_exp_read_id(uint8_t *buf, int len);
/* UART at `baud` (8N1), only while powered. Writes are queued (returns the bytes taken);
 * reads return what arrived (0: nothing). */
bool hal_exp_uart_open(uint32_t baud);
void hal_exp_uart_close(void);
int hal_exp_uart_write(const uint8_t *data, int len);
int hal_exp_uart_read(uint8_t *buf, int cap);
/* One I2C transaction with a chip on the module, on the main bus it shares with the PDA's
 * own chips: write tx[0..ntx) if ntx > 0, then read rx[0..nrx) if nrx > 0, then STOP (the
 * xfer of our chip drivers). Only while powered; os/exp.c refuses the PDA's own addresses.
 * Returns 0, or < 0 (no answer, NACK). */
int hal_exp_i2c(uint8_t addr, const uint8_t *tx, int ntx, uint8_t *rx, int nrx);
/* Is this the address of one of the PDA's own chips on that bus? A module can't have it. */
bool hal_exp_i2c_own(uint8_t addr);

/* ---- Bluetooth (Low Energy) ------------------------------------------------------------ */
/*
 * Same radio chip as Wi-Fi; the chip is powered while either is on. The user's On/Off
 * choice is kept by os/bt.c; deep sleep turns Bluetooth off like Wi-Fi. While on, the
 * device can be found by other Almanacs (it advertises the beam service under `name`)
 * and receives beams.
 *
 * Beaming moves one object of up to HAL_BT_BEAM_MAX bytes between two Almanacs; what the
 * bytes mean is os/beam.c's business. There is one beam buffer, holding either the beam
 * being sent or the one received; while it is taken, incoming beams are answered "busy".
 * To send: hal_bt_beam_buffer() reserves it, fill it, hal_bt_beam_send(); HAL_BT_EV_SENT
 * reports the result and frees it (hal_bt_beam_done() frees one reserved but not sent).
 * A received beam keeps it until hal_bt_beam_done().
 *
 * Keyboards (HID over GATT, boot protocol). One keyboard at a time, remembered by the OS
 * (os/bt.c), which hands it to the HAL with hal_bt_kbd_use(). While Bluetooth is on, the
 * HAL connects to it whenever it is around and awake (pressing a key wakes most
 * keyboards), and passes its key reports to os/hidkey.c. Beaming still works while it
 * is connected.
 * Pairing (hal_bt_kbd_pair) connects to a keyboard found by a scan and pairs with
 * bonding; if the keyboard asks for a passkey, HAL_BT_EV_PASSKEY comes first and
 * hal_bt_passkey() gives the 6 digits the user types on it, then Enter.
 * HAL_BT_EV_PAIRED reports the result; on success the keyboard is connected and the HAL
 * uses it (as if hal_bt_kbd_use() had been called), unpairing the keyboard it used
 * before, if that was another one; on failure the one before stays in use.
 * hal_bt_kbd_forget() disconnects and deletes its pairing keys.
 *
 * Phone link (docs/link.md). A phone or a Web Bluetooth page connects to this device
 * and uses the PDA Link service, which needs an authenticated, bonded link. Pairing a
 * phone is allowed only between hal_bt_phone_pair(true) and (false): when the phone
 * pairs, HAL_BT_EV_PASSKEY comes first (hal_bt_passkey(): the user types it on the
 * phone), then HAL_BT_EV_PHONE_PAIRED with the result; hal_bt_phone_device() then gives
 * its address for the OS to remember, and the phone paired before it (if another) is
 * unpaired. Like the keyboard, the OS hands the remembered phone over with
 * hal_bt_phone_use(). HAL_BT_EV_PHONE reports it connecting or leaving.
 * Messages: a complete request posts HAL_BT_EV_LINK; hal_bt_link_request() gives it in
 * the beam buffer (which it holds; incoming beams are answered "busy" meanwhile), and
 * the response is written into the same buffer and sent with hal_bt_link_reply(), which
 * frees it (len <= 0: no response, just free it).
 *
 * Apps' devices (GATT client, os/pda_ble.c; HAL_VERSION 4). One connection at a time to a
 * device found by a scan (hal_bt_dev_t.uuids: the services it advertises), unencrypted
 * (sensors and lamps seldom pair). hal_bt_gatt_connect() posts HAL_BT_EV_GATT_CONN with
 * HAL_BT_OK or an HAL_BT_E_*; then one operation at a time: a read posts
 * HAL_BT_EV_GATT_DONE with the bytes read (hal_bt_gatt_value() gives them) or an error; a
 * write or a subscribe posts HAL_BT_EV_GATT_DONE with HAL_BT_OK or an error. While
 * subscribed, each notification or indication posts HAL_BT_EV_GATT_VALUE with its length;
 * up to HAL_BT_GATT_QUEUE wait for hal_bt_gatt_value(), then the oldest are dropped.
 * HAL_BT_EV_GATT_GONE: the device left or Bluetooth went off. UUIDs are 16 bytes in the
 * order they are written ("0000180d-0000-1000-8000-00805f9b34fb"); a 16-bit one is that
 * base with its number in bytes 2 and 3.
 */
enum {
    HAL_BT_OFF,
    HAL_BT_STARTING,
    HAL_BT_READY,
    HAL_BT_SCANNING,
    HAL_BT_SENDING, /* connecting to another device and writing a beam */
};
enum {
    HAL_BT_EV_STATE = 1,    /* value = new HAL_BT_* state */
    HAL_BT_EV_SCAN,         /* value = devices found */
    HAL_BT_EV_SENT,         /* value = HAL_BT_OK or HAL_BT_E_* */
    HAL_BT_EV_RECEIVED,     /* value = bytes; read with hal_bt_beam_received() */
    HAL_BT_EV_KBD,          /* value = new HAL_BT_KBD_* state */
    HAL_BT_EV_PASSKEY,      /* pairing needs the passkey typed on the keyboard */
    HAL_BT_EV_PAIRED,       /* value = HAL_BT_OK or HAL_BT_E_* */
    HAL_BT_EV_PHONE,        /* value = new HAL_BT_PHONE_* state */
    HAL_BT_EV_PHONE_PAIRED, /* value = HAL_BT_OK or HAL_BT_E_* */
    HAL_BT_EV_LINK,         /* a link request arrived; value = bytes */
    HAL_BT_EV_GATT_CONN,    /* an app's device: connected (HAL_BT_OK) or not (HAL_BT_E_*) */
    HAL_BT_EV_GATT_DONE,    /* its operation ended: bytes read, HAL_BT_OK, or HAL_BT_E_* */
    HAL_BT_EV_GATT_VALUE,   /* a notification waits; value = its bytes */
    HAL_BT_EV_GATT_GONE,    /* the app's device disconnected */
    HAL_BT_EV_AUDIO,        /* headphones (HAL_VERSION 5): value = new HAL_BT_AUDIO_* state */
    HAL_BT_EV_AUDIO_PAIRED, /* value = HAL_BT_OK or HAL_BT_E_* */
    HAL_BT_EV_AUDIO_ROOM,   /* the headphones' sound has room for more (hal_bt_audio_room) */
    HAL_BT_EV_AUDIO_KEY,    /* a button on them: value = HAL_AOUT_KEY_* */
};
enum {
    HAL_BT_PHONE_NONE,      /* not connected */
    HAL_BT_PHONE_CONNECTED, /* the paired phone is connected (link usable) */
};
enum {
    HAL_BT_KBD_NONE,      /* no keyboard to use */
    HAL_BT_KBD_WAITING,   /* one is remembered but not connected (asleep, away, or off) */
    HAL_BT_KBD_PAIRING,   /* hal_bt_kbd_pair() is running */
    HAL_BT_KBD_CONNECTED, /* typing works */
};
enum {
    HAL_BT_OK = 0,
    HAL_BT_E_NOT_FOUND = -1, /* the other device is gone or did not answer */
    HAL_BT_E_BUSY = -2,      /* it is holding another beam */
    HAL_BT_E_FAILED = -3,
    HAL_BT_E_NO_RADIO = -4,
    HAL_BT_E_TOO_BIG = -5,
    HAL_BT_E_AUTH = -6,    /* pairing refused, or the passkey was typed wrong */
    HAL_BT_E_NOT_KBD = -7, /* paired, but it offers no keyboard */
};
#define HAL_BT_NAME_MAX 24
#define HAL_BT_SCAN_MAX 16
/* The beam buffer (PSRAM on the device): 8 KB until 2026-12-09, 256 KB since, for apps. */
#define HAL_BT_BEAM_MAX (256 * 1024)
/* A phone link message's largest size (docs/link.md), in the same buffer. */
#define HAL_BT_LINK_MAX 8192
#define HAL_BT_UUIDS 4        /* services kept from a device's advertisement */
#define HAL_BT_GATT_MAX 244   /* the longest value read, written or notified */
#define HAL_BT_GATT_QUEUE 8   /* notifications kept for hal_bt_gatt_value() */

typedef struct {
    uint8_t addr[6];
    uint8_t addr_type;
    bool pda;      /* advertises the beam service: an Almanac that can receive */
    bool keyboard; /* advertises the HID service and is not a mouse or game pad */
    bool audio;    /* Classic: headphones, earbuds or a speaker (HAL_VERSION 5) */
    int16_t rssi;
    char name[HAL_BT_NAME_MAX + 1]; /* "" when it gave none */
    uint8_t n_uuids;                       /* services it advertises (HAL_VERSION 4) */
    uint8_t uuids[HAL_BT_UUIDS][16];       /* each in written order (see above) */
} hal_bt_dev_t;

/* Name shown to others, cut to HAL_BT_NAME_MAX; calling it again while on renames. */
void hal_bt_on(const char *name);
void hal_bt_off(void);
int hal_bt_state(void);
/* Looks around for a few seconds, then HAL_BT_EV_SCAN. pda_only: only Almanacs. */
void hal_bt_scan(bool pda_only);
int hal_bt_devices(hal_bt_dev_t *out, int cap); /* last scan, strongest first */
/* Reserves the beam buffer (HAL_BT_BEAM_MAX bytes); NULL while it is taken. */
uint8_t *hal_bt_beam_buffer(void);
/* Sends the first `len` bytes of the beam buffer to `to`. False if it cannot start. */
bool hal_bt_beam_send(const hal_bt_dev_t *to, int len);
/* The beam received, or NULL; stays valid until hal_bt_beam_done(). */
const uint8_t *hal_bt_beam_received(int *len);
void hal_bt_beam_done(void); /* frees the buffer (received, or reserved and not sent) */
/* This device's own address, as others connect to it (NFC handover, os/nfcbeam.c). False
 * while Bluetooth is off. */
bool hal_bt_address(uint8_t addr[6], uint8_t *addr_type);

/* The keyboard to connect to (NULL: none). Works while off too, for the next hal_bt_on(). */
void hal_bt_kbd_use(const hal_bt_dev_t *kb);
void hal_bt_kbd_pair(const hal_bt_dev_t *kb); /* Bluetooth must be ready */
void hal_bt_kbd_cancel(void);                 /* stops a pairing; HAL_BT_EV_PAIRED follows */
void hal_bt_kbd_forget(void);
int hal_bt_kbd_state(void);
uint32_t hal_bt_passkey(void); /* the last passkey to show, 0..999999 (6 digits) */
/* The keyboard in use, as the OS should remember it (after pairing, its address may be
 * the identity address it gave while pairing). False if none. */
bool hal_bt_kbd_device(hal_bt_dev_t *out);

void hal_bt_phone_use(const hal_bt_dev_t *phone); /* NULL: none */
void hal_bt_phone_pair(bool on); /* pairing mode for phones (only while Bluetooth is on) */
void hal_bt_phone_forget(void);  /* disconnects and unpairs the phone in use */
int hal_bt_phone_state(void);
bool hal_bt_phone_device(hal_bt_dev_t *out); /* the phone in use; false if none */
/* The request received (in the beam buffer, writable, HAL_BT_BEAM_MAX bytes), or NULL. */
uint8_t *hal_bt_link_request(int *len);
void hal_bt_link_reply(int len);

/* Apps' devices (see above). False if it cannot start (Bluetooth not ready, one connected
 * already, or an operation runs). */
bool hal_bt_gatt_connect(const hal_bt_dev_t *dev);
void hal_bt_gatt_disconnect(void); /* HAL_BT_EV_GATT_GONE follows if it was connected */
bool hal_bt_gatt_read(const uint8_t svc[16], const uint8_t chr[16]);
bool hal_bt_gatt_write(const uint8_t svc[16], const uint8_t chr[16], const uint8_t *data, int len,
                       bool response);
bool hal_bt_gatt_subscribe(const uint8_t svc[16], const uint8_t chr[16], bool on);
/* The value read last, else the oldest notification waiting (taken): its length, -1 if
 * none; `chr` (if not NULL) gets whose it is. */
int hal_bt_gatt_value(uint8_t *out, int cap, uint8_t chr[16]);

/*
 * Headphones, earbuds and speakers over Classic Bluetooth (A2DP, HAL_VERSION 5;
 * docs/audio-out.md). hal_bt_audio_scan() looks for them (an inquiry of a few seconds) and
 * posts HAL_BT_EV_SCAN; hal_bt_devices() then gives them (`audio` set) after the devices of the
 * last hal_bt_scan(), which it keeps. hal_bt_audio_pair()
 * pairs with one (no code for headphones) and posts HAL_BT_EV_AUDIO_PAIRED; the OS remembers
 * the devices and says which to use with hal_bt_audio_use(), which connects to it (and, while
 * none is connected, lets the remembered ones connect by themselves). HAL_BT_EV_AUDIO reports
 * the state. While connected, sound is written like the built-in output's (hal_aout_*): 48 kHz,
 * 16-bit stereo frames, taken as there is room; the HAL encodes them. hal_bt_audio_forget()
 * deletes a device's pairing keys.
 */
enum {
    HAL_BT_AUDIO_NONE,       /* none in use */
    HAL_BT_AUDIO_WAITING,    /* one is chosen but not connected */
    HAL_BT_AUDIO_CONNECTING,
    HAL_BT_AUDIO_CONNECTED,  /* sound can be started */
    HAL_BT_AUDIO_PLAYING,    /* hal_bt_audio_start() ran */
};
void hal_bt_audio_scan(void);                     /* Bluetooth must be ready */
void hal_bt_audio_pair(const hal_bt_dev_t *dev);
void hal_bt_audio_use(const hal_bt_dev_t *dev);   /* NULL: none (disconnects) */
void hal_bt_audio_forget(const hal_bt_dev_t *dev);
int hal_bt_audio_state(void);
bool hal_bt_audio_start(void);                    /* false unless connected */
int hal_bt_audio_room(void);                      /* frames that fit now */
int hal_bt_audio_write(const int16_t *lr, int frames); /* takes up to room; returns how many */
uint32_t hal_bt_audio_played(void);               /* frames sent since start */
void hal_bt_audio_stop(void);
void hal_bt_audio_volume(int volume);             /* 0..100 (the headphones' own, if they take it) */

/* ---- Built-in sound output (HAL_VERSION 5) --------------------------------------------- */

/*
 * A codec with a speaker and a headphone jack (docs/audio-out.md); none on a device without
 * (hal_aout_caps() == 0). Always 48 kHz, 16-bit stereo, left then right; the OS converts.
 * hal_aout_start() powers it up for the speaker or the headphones; frames are written as there
 * is room (EVT_AOUT HAL_AOUT_EV_ROOM says when), and hal_aout_stop() powers it down. Plugging
 * headphones in or out posts EVT_AOUT HAL_AOUT_EV_JACK with value 1 or 0.
 */
#define HAL_AOUT_RATE 48000
enum { HAL_AOUT_SPEAKER = 1, HAL_AOUT_JACK = 2 };
enum { HAL_AOUT_EV_JACK = 1, HAL_AOUT_EV_ROOM = 2, HAL_AOUT_EV_KEY = 3 };
enum { /* buttons on headphones (HAL_BT_EV_AUDIO_KEY, EVT_AOUT HAL_AOUT_EV_KEY) */
    HAL_AOUT_KEY_PLAY = 1, HAL_AOUT_KEY_PAUSE, HAL_AOUT_KEY_NEXT, HAL_AOUT_KEY_PREV,
};
int hal_aout_caps(void);      /* HAL_AOUT_SPEAKER | HAL_AOUT_JACK, or 0 */
bool hal_aout_jack_in(void);  /* headphones in the jack */
bool hal_aout_start(int where); /* HAL_AOUT_SPEAKER or HAL_AOUT_JACK */
int hal_aout_room(void);
int hal_aout_write(const int16_t *lr, int frames);
uint32_t hal_aout_played(void); /* frames played since start */
void hal_aout_volume(int volume); /* 0..100 */
void hal_aout_stop(void);

/* ---- App memory ------------------------------------------------------------------------ */

/*
 * The app heap behind os_app_alloc() (os.h): 2 MB of PSRAM on the device, as much in the
 * simulator. 8-byte aligned. Never NULL, but *size is 0 if the board's PSRAM failed: then
 * the memory must not be touched.
 */
void *hal_app_heap(size_t *size);

/*
 * The arena Lua apps run in (lua/lua_heap.h), reused by each app in turn: 2 MB of PSRAM.
 * Never NULL, but *size is 0 if the board's PSRAM failed: then the memory must not be
 * touched.
 */
void *hal_lua_arena(size_t *size);

/*
 * The installed-app list (os/pkg.c), kept while the device runs: 1 MB of PSRAM, room for
 * thousands of apps (about 360 bytes each, icon included). 8-byte aligned. Never NULL,
 * but *size is 0 if the board's PSRAM failed: then no apps are listed.
 */
void *hal_pkg_area(size_t *size);

/*
 * Copies of the databases' index files (os/dbindex.c), kept between app switches so an
 * app reopens without reading its index from the card: 2 MB of PSRAM. 8-byte aligned.
 * Its contents are checked before use (they are lost when the PSRAM loses power). Never
 * NULL, but *size is 0 if the board's PSRAM failed: then indexes come from the card.
 */
void *hal_index_cache(size_t *size);

/*
 * The save-behind buffer for ui_fb_save_rows() (menus, dialogs, pickers): at least *size
 * bytes, enough for the whole app area, twice if it can be (a menu or keyboard over a
 * dialog; with room for one, the one below is repainted). PSRAM on boards that have it. NULL (and *size 0)
 * if the board's PSRAM failed; saving then fails and callers redraw instead.
 */
void *hal_ui_save_area(size_t *size);

/*
 * The NFC beam inbox (os/nfcbeam.c): the tag the device acts as while it waits for beams,
 * kept while the device runs. HAL_NFC_AREA_BYTES of PSRAM, 8-byte aligned. Never NULL,
 * but *size is 0 if the board's PSRAM failed: then no beams come over NFC.
 */
#define HAL_NFC_AREA_BYTES (16u * 1024u)
void *hal_nfc_area(size_t *size);

/*
 * The Mail service's buffers (os/mail.c: the accounts' Inbox states, the server's UID list,
 * a message being sent), kept while the device runs. HAL_MAIL_AREA_BYTES of PSRAM, 8-byte
 * aligned. Never NULL, but *size is 0 if the board's PSRAM failed: then Mail does nothing.
 */
#define HAL_MAIL_AREA_BYTES (256u * 1024u)
void *hal_mail_area(size_t *size);

/*
 * The cellular service's buffers (os/cell.c: the modem's line, a text being joined or
 * sent). HAL_CELL_AREA_BYTES of PSRAM, 8-byte aligned. Never NULL, but *size is 0 if the
 * board's PSRAM failed: then the cellular module is not used.
 */
#define HAL_CELL_AREA_BYTES (8u * 1024u)
void *hal_cell_area(size_t *size);

/* PDA Link over Wi-Fi's buffers (os/linknet.c, HAL_VERSION 7): a message coming in, the one being
 * answered and the one going out. PSRAM, 8-byte aligned; *size 0 if it failed (no Wi-Fi sync). */
#define HAL_LINKNET_AREA_BYTES (80u * 1024u)
void *hal_linknet_area(size_t *size);

/* Memory for the template being used and the list of them (os/templates.c), as above. */
#define HAL_TPL_AREA_BYTES (6u * 1024u)
void *hal_tpl_area(size_t *size);

/*
 * A buffer kept from one app to the next (os/qr_act.c: a scanned code handed to the app
 * that takes it, and read by that app while it runs). HAL_HANDOFF_BYTES of PSRAM,
 * 8-byte aligned. Never NULL, but *size is 0 if the board's PSRAM failed.
 */
#define HAL_HANDOFF_BYTES (20u * 1024u)
void *hal_handoff_area(size_t *size);

/*
 * An installed app's controls (os/pda_api.c: PDA_MAX_CONTROLS widgets and their records,
 * about 37 KB on the device, more on a 64-bit PC). HAL_CTL_AREA_BYTES of PSRAM, 8-byte
 * aligned. Never NULL, but *size is 0 if the board's PSRAM failed: then apps get no
 * controls (nor a heap to run in).
 */
#define HAL_CTL_AREA_BYTES (64u * 1024u)
void *hal_ctl_area(size_t *size);

/*
 * Word lists read from the card and the user's own words (os/words.c, docs/words.md).
 * PSRAM (hal/psram_sizes.h: 1 MB on the 8 MB build, 2 MB on 16 MB), 8-byte aligned.
 * Never NULL, but *size is 0 if the board's PSRAM failed: then only the built-in list.
 */
void *hal_words_area(size_t *size);

/* Turning kana into kanji (os/kanji.c, docs/kanji.md): the card dictionary's index and the
 * part being looked at. PSRAM, 8-byte aligned; *size 0 if it failed (typing stays kana). */
#define HAL_KANJI_AREA_BYTES (656u * 1024u)
void *hal_kanji_area(size_t *size);

/* The music player (os/media.c, docs/music.md): its decoder and its queue's names. PSRAM,
 * 8-byte aligned; *size 0 if it failed (no music). */
#define HAL_MEDIA_AREA_BYTES (208u * 1024u) /* +16 KB for the speed (os/stretch.h), revision 74 */
void *hal_media_area(size_t *size);

/* Alert sounds (2026-12-28): a recorded alert or ringtone playing (os/alertwav.c, its file's
 * blocks and their samples), os/alertsnd.c's scratch from HAL_ALERT_SCRATCH_AT and the sound
 * chooser's list from HAL_ALERT_PICK_AT (os/alertsnd_pick.c). PSRAM, 8-byte aligned; *size 0
 * if it failed (tunes only then, the user's choices unread, no chooser). */
#define HAL_ALERT_AREA_BYTES (40u * 1024u)
#define HAL_ALERT_SCRATCH_AT (24u * 1024u)
#define HAL_ALERT_PICK_AT    (32u * 1024u)
void *hal_alert_area(size_t *size);

/* A macro being recorded or played (os/macro.c, 2026-12-09): its text. HAL_MACRO_AREA_BYTES
 * of PSRAM; *size 0 if the PSRAM failed (no macros then). */
#define HAL_MACRO_AREA_BYTES (32u * 1024u)
void *hal_macro_area(size_t *size);

/* Timers and reminders (2026-12-29): the Clock's timers from 0 (apps/clock/clock_timer.c, up
 * to CTIMER_MAX) and card apps' reminders from HAL_SCHED_REMIND_AT (os/remind.c, up to
 * REMIND_MAX). PSRAM, 8-byte aligned; *size 0 if it failed (no timers or reminders then). */
#define HAL_SCHED_AREA_BYTES (192u * 1024u)
#define HAL_SCHED_REMIND_AT  (96u * 1024u)
void *hal_sched_area(size_t *size);

/* The volume bar (ui/volbar.c, 2026-12-29): what is under it while it shows, a byte a pixel.
 * PSRAM; *size 0 if it failed (no bar then). */
#define HAL_VOLBAR_AREA_BYTES (48u * 1024u)
/* The system's texts in the user's language, unpacked (os/tr.c: TR_TEXT_MAX, and the
 * decoder's 36 KB). */
void *hal_tr_area(size_t *size);
#define HAL_TR_AREA_BYTES (192u * 1024u)
void *hal_volbar_area(size_t *size);

/*
 * The clipboard and the undo copy (ui/edit.c, the first 32 KB), the notification list
 * (os/notify.c, from HAL_CLIP_NOTIFY_AT), card apps' settings pages and the undo history
 * (ui/edit.c, from HAL_CLIP_UNDO_AT, 2026-12-09) and the clipboard history (ui/edit.c, from
 * HAL_CLIP_COPIES_AT, 2026-12-17): HAL_CLIP_AREA_BYTES of PSRAM, kept while apps change.
 * *size is 0 if the board's PSRAM failed: then there is no clipboard.
 */
#define HAL_CLIP_AREA_BYTES (128u * 1024u)
#define HAL_CLIP_NOTIFY_AT  (32u * 1024u)
#define HAL_CLIP_APPSET_AT  (40u * 1024u) /* card apps' settings pages (os/appset.c) */
#define HAL_CLIP_UNDO_AT    (48u * 1024u) /* the undo history, to HAL_CLIP_COPIES_AT */
#define HAL_CLIP_COPIES_AT  (96u * 1024u) /* the last copies, to the end */
void *hal_clip_area(size_t *size);

/*
 * The background weather-alert check (os/wxwatch.c): its request and the answer's buffer,
 * HAL_WXWATCH_AREA_BYTES of PSRAM. *size is 0 if the board's PSRAM failed: no checks.
 */
#define HAL_WXWATCH_AREA_BYTES (128u * 1024u)
void *hal_wxwatch_area(size_t *size);
/* Updates over Wi-Fi (os/fwupd.c): HAL_FWUPD_AREA_BYTES of PSRAM; *size 0 if it failed. */
#define HAL_FWUPD_AREA_BYTES (32u * 1024u)
void *hal_fwupd_area(size_t *size);

/* ---- Native apps (sdk/include/pda_native.h, os/native_rt.c) ------------------------------
 * Loads the native app in package folder `dir` (`native` is the manifest's "native" file,
 * e.g. "app.bin"), calls its pda__entry() with `table` and returns its entry points, or
 * NULL with `err` filled. The device reads the file for its processor (app.bin,
 * app.riscv32.bin) into the app heap (native_rt_load_bin()); the simulator loads the app.so beside it. One at a time;
 * hal_native_close() unloads it after the app's stop(). */
struct pda_api_table;
const pda_app_t *hal_native_open(const char *dir, const char *native,
                                 const struct pda_api_table *table, char *err, int cap);
void hal_native_close(void);
/* The processor native apps must be made for (PDA_MACHINE_*), or -1: this device runs none.
 * (The simulator says what the device it plays has, though it runs app.so.) */
int hal_native_machine(void);

/* ---- Events / power -------------------------------------------------------------------- */

/*
 * Called by the OS when its event queue is empty. Blocks (in the lowest power state the
 * platform allows) until an event has been posted or timeout_ms elapses.
 * timeout_ms < 0 means wait forever.
 */
void hal_wait_for_event(int32_t timeout_ms);

/* Wake whoever is blocked in hal_wait_for_event(). Safe to call from interrupts. */
void hal_signal_event(void);

/* ---- Background work (HAL_VERSION 8, 2026-12-31) ---------------------------------------- */

/*
 * Long work the screen must not wait for (text read aloud: os/speech.c). fn(arg) is called again
 * and again, in a task of its own on the processor's other core where it has one (core 1 on the
 * RP2350), below the OS's priority, while it returns true; once it returns false the task sleeps
 * until hal_worker_wake(). NULL: no worker here (the simulator's scripts, the unit tests), and
 * the caller does the work in its own loop as before.
 */
typedef struct hal_worker hal_worker_t;
hal_worker_t *hal_worker_start(const char *name, bool (*fn)(void *arg), void *arg, unsigned stack_bytes);
void hal_worker_wake(hal_worker_t *w);

/* A lock for what a worker and the OS share. NULL where there are no workers: locking it then
 * does nothing. Not recursive. */
typedef void *hal_mutex_t;
hal_mutex_t hal_mutex_new(void);
void hal_mutex_lock(hal_mutex_t m);
void hal_mutex_unlock(hal_mutex_t m);

/*
 * Turning off (the OS's auto-off and power button, os.h). The OS has stopped the app,
 * saved and blanked the screen. The board powers down until a wake source: a tap, a
 * button, the RTC alarm at `wake_rtc` (hal_rtc_get() seconds; < 0 = none), the module
 * INT, or USB power. Waking restarts the OS (like a reboot, with the card and radios off);
 * `keep` (up to HAL_POWER_KEEP_MAX bytes, kept in retained RAM) then comes back from
 * hal_power_resume(). Returns true after such a wake where the platform can return (the
 * simulator), false if it could not turn off.
 */
#define HAL_POWER_KEEP_MAX 256
bool hal_power_can_off(void);
bool hal_power_off(int64_t wake_rtc, const void *keep, size_t len);
/* After waking from hal_power_off(): copies `keep` to out and returns its length (once);
 * 0 after a cold boot or reboot. */
size_t hal_power_resume(void *out, size_t cap);
/* Why the last hal_power_off() ended: the RTC time it was given (TIMER), or a tap, a
 * button, the module, USB, NFC or a charging pad (USER). COLD after a cold boot or reboot. */
typedef enum { HAL_WAKE_COLD, HAL_WAKE_TIMER, HAL_WAKE_USER } hal_wake_t;
hal_wake_t hal_power_wake_cause(void);
/* Dozing (os.c): "off" to the user (screen blank, light off) while background work goes
 * on, e.g. a GPS track recording. The OS keeps running; the board saves what it can
 * (Phase 2: the display's boost off, slower clocks; measured, docs/power-log.md). */
void hal_power_doze(bool on);
/* Sleeping in place while dozing (a closed phone set to Sleep, docs/phone.md "Battery life"): the
 * processor's clocks stop with all memory and pins kept until an event can be had (a key, the lid,
 * the module's INT or the modem's ring line, USB, the charger, the RTC's alarm) or ms pass (-1: no
 * limit); then it goes on where it was, and the event is waiting. False if the board can't yet:
 * the caller waits awake (port/common: Phase 2, with the board in hand). */
bool hal_power_nap(int32_t ms);

/*
 * Where power comes from (the BQ25185 charger's status pins, a USB VBUS sense line and
 * the Qi receiver's status pin, CLAUDE.md §2). USB and the wireless pad both feed the
 * charger; either one wakes the device. A change posts EVT_POWER (ctl.value = the new
 * flags), and so does a new battery reading (hal_battery_mv).
 */
#define HAL_PWR_USB      0x1u  /* USB power present */
#define HAL_PWR_WIRELESS 0x2u  /* on a wireless charging pad */
#define HAL_PWR_CHARGING 0x4u  /* the battery is charging */
#define HAL_PWR_FULL     0x8u  /* charging finished (still on outside power) */
#define HAL_PWR_FAULT    0x10u /* on outside power, but the charger stopped (too hot or
                                * cold, input too high, timer expired) */
unsigned hal_power_source(void);
/* The battery's voltage in mV from its last reading (taken now and then by the platform:
 * about once a minute while awake, never while asleep), or -1 if unknown. The OS turns it
 * into a percentage (os/battery.h). */
int hal_battery_mv(void);

/*
 * Front light and brightness wheel (CLAUDE.md §2). The wheel is a thumbwheel
 * potentiometer the platform reads a few times a second while awake (never while asleep,
 * when it is unpowered); when its smoothed position changes it posts EVT_WHEEL (ctl.value
 * = the new level). The OS sets the light from it (os/light.c).
 */
/* The wheel's position, 0..100, or -1 if there is no wheel (or no reading yet). */
int hal_wheel_level(void);
/* Front light brightness, 0 (off) to 100. The platform maps it to what the eye sees as
 * even steps. */
void hal_light_set(int pct);

/*
 * The buzzer and the vibration motor (PDA_FEAT_SOUND, PDA_FEAT_VIBRATE). The OS plays a row
 * of tones (os/sounds.c has the patterns); the platform keeps the time, so it goes on while
 * the OS works or waits.
 */
typedef struct {
    uint16_t hz; /* 0: silence */
    uint16_t ms;
    bool shake; /* the motor runs meanwhile */
} hal_tone_t;
#define HAL_TONES_MAX 64 /* a ringtone's tune (os/alertsnd.h); 8 before 2026-12-28 */
/* Plays the row (copied) `times` times over, in place of what is playing. n 0: silence. */
void hal_tones(const hal_tone_t *t, int n, int times);
/* Written by the parts, for port/common/tones.c: a tone from now on (0: none), the motor. */
void hal_buzzer(int hz);
void hal_vibrate(bool on);
/* Where the tones are heard (docs/audio-out.md "Alerts on the speaker"): a buzzer part, or the
 * built-in speaker, for which port/common/tones.c makes them as samples through hal_aout_*.
 * hal_tone_outs(): what this device has, HAL_TONE_* bits (the speaker once the codec answered).
 * hal_tone_out(): where rows play from the next one on, and the speaker's volume 0..100 for
 * them. hal_tones_free(): stops tones on the speaker and returns once the codec is free (the
 * OS's own sound, os/aout.c, calls it before hal_aout_start()). */
enum { HAL_TONE_BUZZER = 1, HAL_TONE_SPEAKER = 2 };
int hal_tone_outs(void);
void hal_tone_out(int where, int volume);
void hal_tones_free(void);

/* The flashlight (docs/phone.md "Flashlight"): a white LED beside the camera through a flash
 * driver (SGM3140, AW3641 class), brought by a part (torch_pwm); hal/absent/torch.c says there is
 * none. The steady light is dimmed by a pulse-width input; the photo flash is a brighter pulse
 * that the driver itself ends after its safe time. */
bool hal_torch_present(void);
void hal_torch_set(int pct);   /* the steady light: 0 off, 1-100 */
void hal_torch_flash(bool on); /* the photo flash, around one picture */

/* 32 random bits (the RP2350's TRNG; the host's random source in the simulator). */
uint32_t hal_random(void);

/* Interrupt-safe critical section for short sections that touch shared state. */
uint32_t hal_critical_enter(void);
void hal_critical_exit(uint32_t state);

/* ---- Logging --------------------------------------------------------------------------- */

typedef enum { HAL_LOG_DEBUG, HAL_LOG_INFO, HAL_LOG_WARN, HAL_LOG_ERROR } hal_log_level_t;

void hal_log(hal_log_level_t level, const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
void hal_vlog(hal_log_level_t level, const char *tag, const char *fmt, va_list ap);

#define LOG_D(tag, ...) hal_log(HAL_LOG_DEBUG, tag, __VA_ARGS__)
#define LOG_I(tag, ...) hal_log(HAL_LOG_INFO, tag, __VA_ARGS__)
#define LOG_W(tag, ...) hal_log(HAL_LOG_WARN, tag, __VA_ARGS__)
#define LOG_E(tag, ...) hal_log(HAL_LOG_ERROR, tag, __VA_ARGS__)

#ifdef __cplusplus
}
#endif

/* Whether p points to a constant of the firmware (a text in the code) and not to RAM; true also
 * if the port can't tell. The toolkit translates only the system's own texts by it (os/tr.h). */
bool hal_is_const(const void *p);

#endif /* PDA_HAL_H */
