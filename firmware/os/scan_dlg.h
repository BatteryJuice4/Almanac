/*
 * scan_dlg.h — reading one code with the camera, for any app (pda_scan_code, revision 68): a
 * dialog with the viewfinder until a code of the kinds asked for is read, or the user
 * cancels. The camera (built in or a module) is powered only while the dialog is open.
 */
#ifndef PDA_OS_SCAN_DLG_H
#define PDA_OS_SCAN_DLG_H

#include <stddef.h>

/* Kinds asked for (0: any), as pda.h's PDA_SCAN_*. */
enum { SCAN_QR = 1, SCAN_PRODUCT = 2 };

/* Memory the dialog needs (the viewfinder's): the caller lends it. */
size_t scan_dlg_mem_size(void);

/* Whether there is a camera to scan with (built in, or a module plugged in). */
int scan_dlg_camera(void);

/* Runs the dialog. Returns the code's kind (CAM_SYM_QR, CAM_SYM_EAN13, CAM_SYM_EAN8) with its
 * text in out (cap bytes, NUL added, cut to fit), 0 if cancelled (or the device went to sleep
 * or the camera was taken away). */
int scan_dlg_run(const char *title, int kinds, char *out, int cap, void *mem, size_t mem_cap);

#endif
