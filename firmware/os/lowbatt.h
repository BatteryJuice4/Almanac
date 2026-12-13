/*
 * lowbatt.h — the battery running out: a notice at LOWBATT_LOW, a dialog at LOWBATT_VERY,
 * and below LOWBATT_EMPTY the device turns itself off (the app stops and saves first), so
 * the card is never written while the voltage collapses. The clock and the alarms go on:
 * they need almost nothing, and a ringing alarm still wakes the device.
 *
 * Each step is told once; charging, or a level LOWBATT_HYST above the step, makes it news
 * again. What was told survives turning off (the OS's resume record). On outside power, or
 * with no battery reading, nothing happens.
 *
 * Voltage sags under load (Wi-Fi, vibration), so being empty has to last LOWBATT_GRACE_MS:
 * longer than the time between two readings (power_bq25185.c: 60 s). Woken while still
 * empty, the device stays on for LOWBATT_AGAIN_MS only.
 *
 * PROVISIONAL levels: checked again when the real cell is measured (os/battery.c's table).
 */
#ifndef PDA_OS_LOWBATT_H
#define PDA_OS_LOWBATT_H

#include <stdbool.h>
#include <stdint.h>

#define LOWBATT_LOW      15 /* percent */
#define LOWBATT_VERY     5
#define LOWBATT_EMPTY    2
#define LOWBATT_HYST     3
#define LOWBATT_GRACE_MS 70000
#define LOWBATT_AGAIN_MS 20000

typedef enum { LOWBATT_OK, LOWBATT_TOLD_LOW, LOWBATT_TOLD_VERY, LOWBATT_TOLD_EMPTY } lowbatt_t;

/* The step for a level (percent, -1 unknown) after `told`: pure, for the tests. */
lowbatt_t lowbatt_step(int percent, bool outside_power, lowbatt_t told);

void lowbatt_init(void);
/* Looks at the latest reading; tells the user what is new. Cheap: call it often. */
void lowbatt_check(void);
/* Until the device must turn itself off: ms, 0 = now, -1 = no need. */
int32_t lowbatt_off_wait(void);
/* Too little left for background wakes (mail, weather). */
bool lowbatt_saving(void);

/* The resume record's part (os.c). */
int lowbatt_keep(void);
void lowbatt_restore(int told);

#endif
