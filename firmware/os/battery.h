/*
 * battery.h — the battery's charge in percent, from its voltage (hal_battery_mv) and the
 * charger's state (hal_power_source). There is no fuel gauge (CLAUDE.md §2): a voltage
 * table for a Li-ion cell at the device's light load does the job, with an allowance for
 * the higher voltage while charging.
 */
#ifndef PDA_OS_BATTERY_H
#define PDA_OS_BATTERY_H

/* While charging the cell reads about this much above its resting voltage (charge
 * current times the cell's resistance). PROVISIONAL: measure with the real cell and the
 * charge current set by ISET. */
#define BATTERY_CHARGE_RISE_MV 100

/* 0..100 for a voltage `mv` with power flags `pwr` (HAL_PWR_*); -1 if mv is unknown
 * (<= 0). FULL gives 100; while charging it stops at 99 until the charger says done. */
int battery_percent_of(int mv, unsigned pwr);
/* The same for the current reading (pda_battery_percent). */
int battery_percent(void);

#endif /* PDA_OS_BATTERY_H */
