/*
 * devinfo.h — a summary of the device for Almanac Desktop's Device page (docs/link.md "Device
 * summary"): name, OS version, battery, space, the power history and the installed apps, as
 * JSON. Written to the card as PDA/.device.json when USB sync starts and when a sync over the
 * link ends; answered by the link's `device` request.
 */
#ifndef PDA_OS_DEVINFO_H
#define PDA_OS_DEVINFO_H

#include <stdbool.h>

#define DEVINFO_FILE    "/sd/PDA/.device.json"
#define DEVINFO_VERSION 1
#define DEVINFO_DAYS    14 /* the power history it carries, at most */

/* The summary into out (cap bytes); its length, or -1 if not even the start fits. The power
 * history is cut to what fits (the newest kept). Uses the app heap for a moment. */
int devinfo_build(char *out, int cap);
/* Writes DEVINFO_FILE (the card must be mounted). */
bool devinfo_save(void);

#endif
