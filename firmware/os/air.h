/*
 * air.h — airplane mode: every radio off with one switch, and back as they were with another.
 * Turning it on turns Wi-Fi, Bluetooth and Cellular off (remembering which were on), stops
 * NFC from waiting for other devices and from waking the Almanac, and takes the power from a
 * module or part that sends by itself (Meshtastic, the cellular modem), also when it is
 * plugged in later. GPS only listens and goes on; infrared is light.
 * As on other devices, Wi-Fi and Bluetooth may be turned on again while it lasts.
 * Settings: "air.on", and "air.was" (AIR_* bits: what to turn on again).
 */
#ifndef PDA_OS_AIR_H
#define PDA_OS_AIR_H

#include <stdbool.h>
#include <stdint.h>

bool air_on(void);
/* Saved at once; EVT_NOTIFY tells the marks on the screen. */
void air_set(bool on);
/* For the power of modules and built-in parts: does one with these features (HAL_FEAT bits)
 * have to stay off now? */
bool air_stops(uint32_t features);
/* Cellular can't be turned on now: says so to the user. False when it can. */
bool air_refuses(void);

#endif
