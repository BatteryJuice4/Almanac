/*
 * port.h — what the rest of the firmware needs from a chip (docs/porting.md).
 *
 * This is the whole job of a port to a new chip: firmware/port/<chip>/ writes these
 * functions, and the parts (drivers/), the common code (port/common/) and the OS run on
 * top of them. Nothing here knows which parts a device has or on which pins: that is in
 * firmware/devices/<name>/. Start from firmware/port/template/.
 *
 *   hal.h    what the OS asks for ("draw these lines", "is the pen down")
 *   port.h   what the chip can do ("send these bytes", "tell me when this pin falls")
 *
 * A real-time kernel with tasks is assumed (FreeRTOS on the RP2350). Functions may be
 * called from any task, and on any core, unless it says otherwise; "interrupt" below
 * marks those that are also called from interrupt handlers.
 */
#ifndef PDA_HAL_PORT_H
#define PDA_HAL_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "port_cfg.h" /* the port's own: PORT_BIG, PORT_KEEP, PORT_* limits (see below) */

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The version of hal.h and port.h. It goes up when the meaning of a function changes or
 * one is added that a port must write; docs/porting.md lists what changed. A port says
 * which one it was written for in its port_cfg.h (PORT_HAL_VERSION).
 */
#define HAL_VERSION 9
#if PORT_HAL_VERSION != HAL_VERSION
#error "this port was written for another HAL version: see docs/porting.md, HAL versions"
#endif

/*
 * port_cfg.h defines:
 *   PORT_HAL_VERSION     the HAL_VERSION the port was written for
 *   PORT_IS_CONST(p)     optional: true if p is in the flash with the code and its constants
 *   PORT_NAME            the chip, for the boot log: "RP2350"
 *   PORT_BIG(name)       put a static array in the big, slow memory (PSRAM), not
 *                        initialised: static uint8_t PORT_BIG("app") heap[...];
 *   PORT_KEEP(var)       put a static variable in memory kept while turned off
 *   PORT_UI_STACK_BYTES  the stack of the OS's task (native code for Lua needs ~45 KB)
 */

/* ---- Time ------------------------------------------------------------------------------ */

uint64_t port_time_us(void); /* since the start; never goes back. Interrupt. */
/* Gives the processor away for at least `ms` (0: 1). Before the kernel runs: just waits. */
void port_sleep_ms(unsigned ms);
/* Waits without giving the processor away: for a chip's microseconds only. */
void port_spin_us(unsigned us);

/* ---- Tasks, locks and signals ---------------------------------------------------------- */

typedef enum {
    PORT_PRIO_WORK = 0,   /* long work in the background (hal_worker_start: speech): below the OS,
                           * on the core it does not use where there are two (HAL_VERSION 8) */
    PORT_PRIO_LOW = 1,    /* the console */
    PORT_PRIO_NORMAL = 2, /* the OS, slow readings */
    PORT_PRIO_HIGH = 3,   /* pen, buttons, NFC: short work that can't wait */
} port_prio_t;

/* Starts a task; fn returning ends it. False: no memory. */
bool port_task(const char *name, void (*fn)(void *arg), void *arg, unsigned stack_bytes,
               port_prio_t prio);

/* The stacks of the tasks port_task started (HAL_VERSION 9; the console's `stacks`): up to max of
 * them into out; returns how many were written. free_min: the fewest bytes the task's stack has had
 * free since it started (its high-water mark), so stack_bytes - free_min is the most it has used. A
 * port that can't tell returns 0. */
typedef struct {
    char name[16];
    unsigned stack_bytes, free_min;
} port_stack_t;
int port_task_stacks(port_stack_t *out, int max);

/* A lock between tasks. NULL, and before the kernel runs: nothing is locked. */
typedef void *port_lock_t;
port_lock_t port_lock_new(void);
void port_lock(port_lock_t l);
bool port_trylock(port_lock_t l);
void port_unlock(port_lock_t l);

/* A signal: give sets it, take waits for it and clears it. Giving twice is giving once. */
typedef void *port_sem_t;
#define PORT_FOREVER (-1)
port_sem_t port_sem_new(void);
void port_sem_give(port_sem_t s);         /* Interrupt. */
bool port_sem_take(port_sem_t s, int ms); /* false: `ms` went by without it */

/* Calls fn once, `ms` after the last port_timer_start(), from a task of the port's. */
typedef void *port_timer_t;
port_timer_t port_timer_new(const char *name, unsigned ms, void (*fn)(void));
void port_timer_start(port_timer_t t); /* or starts it over */
void port_timer_stop(port_timer_t t);

/* A few lines that no interrupt and no other core may cut into. Interrupt. Not nested. */
uint32_t port_critical_enter(void);
void port_critical_exit(uint32_t state);

/* ---- Pins ------------------------------------------------------------------------------ */

typedef enum {
    PORT_FLOAT,    /* input, no pull: what a pin to an unpowered part must be */
    PORT_PULLUP,   /* input */
    PORT_PULLDOWN, /* input */
    PORT_LOW,      /* output, driven low */
    PORT_HIGH,     /* output, driven high */
} port_pin_mode_t;

void port_pin(int pin, port_pin_mode_t mode); /* also takes it back from a bus */
void port_pin_set(int pin, bool high);        /* an output. Interrupt. */
bool port_pin_get(int pin);                   /* Interrupt. */

/* Pins on an I2C output expander (pins.h: XPIN_I2C_ADDR; port/common/xpin.c): pin numbers from
 * PORT_XPIN_BASE are its pins 0-7. port_pin, port_pin_set and port_pin_get take them too, over
 * I2C: not from an interrupt, and port_pin_watch refuses them. For slow lines only, such as a
 * part's power switch. Every port hands them to xpin_mode / xpin_set / xpin_get. */
#include "port_xpin.h" /* PORT_XPIN_BASE, PORT_XPIN(n) */

/* Calls fn (from the interrupt) when the pin does `when`, once it is turned on with
 * port_pin_watch_on(). With PORT_ONCE it turns itself off as it fires, until it is turned
 * on again; a level (PORT_IS_LOW) must have it. One watcher per pin. */
#define PORT_FALLS  0x1u
#define PORT_RISES  0x2u
#define PORT_IS_LOW 0x4u
#define PORT_ONCE   0x8u
bool port_pin_watch(int pin, unsigned when, void (*fn)(int pin)); /* false: no room */
void port_pin_watch_on(int pin, bool on); /* on: forgets edges from before. Interrupt. */

/* ---- Buses ----------------------------------------------------------------------------- */

/*
 * The device's I2C bus (pins.h: PIN_I2C_*), shared by its parts and a plugged-in module.
 * port_i2c writes tx, then, if nrx > 0, reads rx after a repeated start. Locked; 0, or -1
 * (no answer). port_i2c_there: does anything answer at this address? Also false while a
 * line is stuck low. For looking for parts at the start.
 */
int port_i2c(uint8_t addr, const uint8_t *tx, size_t ntx, uint8_t *rx, size_t nrx);
bool port_i2c_there(uint8_t addr);

/* SPI, as the master. The chip select stays the caller's (port_pin_set). */
#define PORT_NO_PIN (-1)
typedef struct {
    int unit;            /* which of the chip's SPI blocks */
    int sck, mosi, miso; /* pins; miso may be PORT_NO_PIN: nothing is ever read */
    int mode;            /* 0-3: CPOL x 2 + CPHA */
} port_spi_t;
void port_spi_open(const port_spi_t *s, uint32_t hz);
uint32_t port_spi_speed(const port_spi_t *s, uint32_t hz); /* returns the speed it got */
/* tx or rx may be NULL; then `fill` is sent, or what comes is dropped. */
void port_spi_xfer(const port_spi_t *s, const uint8_t *tx, uint8_t *rx, size_t n, uint8_t fill);
void port_spi_close(const port_spi_t *s); /* its pins are then PORT_FLOAT */

/* A serial port, 8N1, with the caller's buffers (sizes: powers of two). `arrived` is
 * called from the interrupt (or a port's own task) when bytes come in, and again only after
 * port_uart_read() has emptied the buffer; `waiting` is at least 1. The port keeps its places
 * in the last four fields. */
typedef struct {
    int unit; /* which of the chip's UARTs */
    int tx, rx;
    uint8_t *txbuf, *rxbuf;
    unsigned txsize, rxsize;
    void (*arrived)(void *ctx, int waiting);
    void *ctx;
    volatile unsigned tx_head, tx_tail, rx_head, rx_tail;
    volatile bool open, told;
} port_uart_t;
bool port_uart_open(port_uart_t *u, uint32_t baud); /* open already: changes the speed */
int port_uart_write(port_uart_t *u, const uint8_t *data, int len); /* bytes it had room for */
int port_uart_read(port_uart_t *u, uint8_t *buf, int cap);
void port_uart_close(port_uart_t *u); /* its pins are then PORT_FLOAT */

/*
 * A clock and a data line, least significant bit first, one way only: how memory LCDs are
 * written. Data changes while the clock is low. _send returns while the bytes are still
 * going out (they must stay as they are) after waiting for the send before; _wait waits for
 * the very last bit. Both give the processor away meanwhile.
 */
bool port_sout_open(int clk, int data, uint32_t hz);
void port_sout_send(const uint8_t *data, size_t n);
void port_sout_wait(void);

/*
 * I2S out (HAL_VERSION 5): 16-bit stereo, the chip the clock master (BCLK = 32 x rate, LRCLK
 * = rate), for an audio DAC. `ring` holds `frames` stereo frames (L, R interleaved) and
 * must stay where it is until _close; it plays round and round. Each time half of it has
 * gone out, `half(which)` runs in an interrupt with the half (0 or 1) that is free to fill
 * again. _open starts with the ring as it is (fill it first). False: no I2S here, or the
 * pins can't do it. BCLK and LRCLK are next to each other on some chips (lrclk = bclk + 1
 * on the RP2350's PIO).
 */
bool port_i2s_open(int bclk, int lrclk, int data, uint32_t rate, int16_t *ring, unsigned frames,
                   void (*half)(int which));
void port_i2s_close(void); /* its pins are then PORT_FLOAT */

/* ---- Analog ---------------------------------------------------------------------------- */

/* A pulse-width output, duty 0..65535; 0 drives the pin low with nothing running. */
void port_pwm(int pin, uint32_t hz, unsigned duty);
/* A pin's voltage in mV, several readings averaged; -1: not an analog pin. */
int port_adc_mv(int pin);

/* ---- The chip's own flash (the /flash volume, drivers/fs_flash.c) ----------------------- */

/* An area the firmware never uses. Offsets are from its start. */
#define PORT_FLASH_PAGE   256u  /* smallest write */
#define PORT_FLASH_SECTOR 4096u /* smallest erase */
uint32_t port_flash_size(void); /* bytes; 0: none, or the firmware has grown into it */
void port_flash_read(uint32_t off, void *buf, size_t n);
bool port_flash_write(uint32_t off, const void *buf, size_t n); /* whole pages, erased before */
bool port_flash_erase(uint32_t off, size_t n);                  /* whole sectors */

/* ---- Firmware updates: a second slot for the next version (HAL_VERSION 6) ----------------
 * Updates over Wi-Fi (os/fwupd.c, docs/firmware-update.md): the new version is written into
 * the slot the firmware is not running from, then started once on trial. If it doesn't call
 * port_fw_keep() soon after starting (it crashed, or hung), the chip goes back to the old
 * one by itself. A chip without slots says so from port_fw_slot() and has nothing else to do.
 * Offsets are from the slot's start; whole PORT_FLASH_PAGEs and PORT_FLASH_SECTORs, as above. */
uint32_t port_fw_slot(void); /* the other slot's bytes; 0: none (no second slot) */
bool port_fw_trial(void);    /* this start is a new version's trial, not kept yet */
bool port_fw_erase(uint32_t off, size_t n);
bool port_fw_write(uint32_t off, const void *buf, size_t n); /* the buffer may be anywhere */
void port_fw_read(uint32_t off, void *buf, size_t n);
void port_fw_start(void); /* restarts into the other slot, on trial; returns only if it can't */
bool port_fw_keep(void);  /* the trial went well: this version stays */

/* ---- Memory, chance, native code -------------------------------------------------------- */

/* Whether PORT_BIG memory works, and how much there is. */
bool port_big_ok(const void *p, size_t n); /* all of it is there */
size_t port_big_size(void);

/* 32 bits from a source good enough for keys. */
uint32_t port_random(void);

/* Called after a native app's code was written to memory, before it runs: caches. */
void port_code_written(void);

/* ---- Turning off ------------------------------------------------------------------------ */

/*
 * Everything off but the wake lines, the timer and PORT_KEEP memory. Waking starts the
 * firmware from the beginning. port/common/power_off.c does the rest.
 */
typedef struct {
    int pin;
    bool high; /* the level that wakes */
} port_wake_line_t;
#define PORT_WOKE_COLD  (-1) /* not a wake: power on, or a restart */
#define PORT_WOKE_TIMER (-2)
#define PORT_WOKE_OTHER (-3)

/* How many wake lines port_off can watch; 0: this port cannot turn off yet. */
int port_wake_lines(void);
/* Returns only if it did not work (an error number, not 0). `timer_ms` 0: no timer.
 * The card, the display and the radio are stopped already. What port_pin() drives must stay
 * driven while off: those pins hold the parts' power switches. */
int port_off(const port_wake_line_t *line, int n, uint32_t timer_ms);
/* What ended the last port_off(): the number of the line, or PORT_WOKE_*. */
int port_woke_by(void);

/* ---- The console ------------------------------------------------------------------------ */

/* printf goes to the port's serial console (over USB or a UART). */
int port_getchar(void); /* waits for a character */
bool port_console_wait(unsigned ms); /* is someone there? Waits up to `ms` to find out. */
void port_restart(void);
void port_bootloader(void); /* ready for new firmware, if the chip has such a mode */
/* What only this port knows: printed by `status`, and its own commands (false: not one
 * of its). port_help prints their lines. */
void port_status(void);
/* After a start that was a wake from the deepest sleep: one line on it (how long, and whether
 * the memory kept through it was intact), as `status` prints it; 0 and "" after any other
 * start, or on a chip without such a sleep. Returns the line's length. (The bring-up kit's
 * card run writes it to its log: docs/bringup.md.) */
int port_wake_note(char *out, int cap);
void port_help(void);
bool port_command(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* PDA_HAL_PORT_H */
