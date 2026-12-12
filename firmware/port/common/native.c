/*
 * native.c — native apps on the device (hal_native_open, hal.h): app.bin is read into the
 * app heap, checked and relocated (os/native_rt.c, os/native_bin.c), and its entry is
 * called with the system's table. The memory goes with the app heap when the app stops.
 *
 * app.bin holds Thumb code for an Arm Cortex-M33 (sdk/native/). A chip of another kind
 * links hal/absent/native.c instead, and then says it can't run them.
 *
 * UNTESTED ON HARDWARE. To check on the RP2350: code runs from PSRAM through the XIP cache
 * (the same cached alias it was written through, so no cache maintenance should be needed,
 * but verify); nothing marks PSRAM execute-never (MPU off; check the SAU/IDAU attribution
 * if the firmware runs Secure); the FPU is on for apps built hard-float.
 */
#include <stdio.h>

#include "hal.h"
#include "os/native_rt.h"
#include "pda_native.h"
#include "port.h"

const pda_app_t *hal_native_open(const char *dir, const char *native,
                                 const struct pda_api_table *table, char *err, int cap)
{
    uintptr_t entry = native_rt_load_bin(dir, native, err, cap);
    if (!entry) {
        return NULL;
    }
    port_code_written(); /* the code just written is what runs */
    typedef const pda_app_t *(*entry_fn)(const pda_api_table_t *);
    const pda_app_t *app = ((entry_fn)entry)((const pda_api_table_t *)table);
    if (!app) {
        snprintf(err, (size_t)cap, "the app's entry returned nothing");
    }
    return app;
}

void hal_native_close(void)
{
    /* Nothing to do: the image is in the app heap, released after the app stops. */
}
