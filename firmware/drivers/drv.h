/*
 * drv.h — starting a device's parts, and what they tell each other (docs/porting.md).
 *
 * A part's file in drivers/ (or a port's) has one `const drv_t drv_<name>`; the device lists
 * the parts it has in devices/<name>/device.cmake (PDA_PARTS), and the build makes the
 * table below from that list. drv_start_all() starts them in that order, at the start of
 * the OS's task. A part that is not there must not stop the rest: its start() says
 * DRV_MISSING, and its hal_* functions go on saying "not here".
 */
#ifndef PDA_DRV_H
#define PDA_DRV_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    DRV_PRESENT, /* it answered */
    DRV_MISSING, /* it did not, or it failed */
    DRV_UNSEEN,  /* it can't be asked (a display that is only written to) */
    DRV_OFF,     /* not fitted, or what it needs is missing */
} drv_state_t;

typedef struct {
    const char *name; /* "clock (RV-3032-C7)" */
    drv_state_t (*start)(void);
} drv_t;

/* The device's table (made by firmware/parts.cmake). `needs`: start it only if that one is
 * there, such as the parts of a board that may not be attached. */
typedef struct {
    const drv_t *drv;
    const drv_t *needs; /* or NULL */
} drv_use_t;
extern const drv_use_t device_drvs[];
extern const int device_drv_count; /* DRV_MAX at most */
#define DRV_MAX 24

int drv_start_all(void); /* logs each one; returns how many are missing */
bool drv_present(const drv_t *d);
/* For `status`: the i-th part, its state and note. */
const char *drv_info(int i, drv_state_t *state, const char **note);
const char *drv_state_name(drv_state_t s);
/* From a part, about itself, at any time: a few words for `status` ("GP40, 3996 mV"). */
void drv_note(const drv_t *d, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void drv_set_state(const drv_t *d, drv_state_t s);

/* For a part on the device's I2C bus: is it there (port_i2c_there)? There or not, the address
 * is now this device's, and no module may use it. */
bool drv_i2c_there(uint8_t addr);
bool drv_i2c_own(uint8_t addr);

/* ---- Turning off (port/common/power_off.c) ------------------------------------------------ */

/*
 * A part that can wake the device says which line does it, once, when it starts. `clock`:
 * this is the clock's alarm (a wake by itself, not by the user). `now` (or NULL): asked
 * each time, whether the line counts this time.
 */
void drv_wake_line(int pin, bool high, bool clock, bool (*now)(void));
/* fn(true) just before turning off: save what must be saved, switch yourself off; false
 * stops it ("not now"). fn(false): it did not happen after all, go on as before. */
void drv_before_off(bool (*fn)(bool off));
bool drv_off_prepare(void); /* runs them all; false (and undone) if one said no */
void drv_off_undo(void);

#endif /* PDA_DRV_H */
