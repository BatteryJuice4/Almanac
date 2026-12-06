/*
 * camera.h — a session with the camera module (docs/camera.md): HELLO, the viewfinder,
 * photos streamed into a file, decoded codes. The Camera app opens it with memory from
 * its heap (no static SRAM is used) and passes HAL_EXP_EV_UART events to camera_handle();
 * news comes back through the listener.
 */
#ifndef PDA_OS_CAMERA_H
#define PDA_OS_CAMERA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "os/cam_proto.h"
#include "os/evt.h"

typedef enum {
    CAMERA_EV_INFO = 1,   /* the module answered HELLO: camera_info() */
    CAMERA_EV_FRAME,      /* a whole viewfinder frame: camera_frame() (draw it now) */
    CAMERA_EV_PHOTO_MORE, /* more of the photo arrived: camera_photo_percent() */
    CAMERA_EV_PHOTO_DONE, /* the photo is saved */
    CAMERA_EV_PHOTO_FAIL, /* it was not (camera_error() says why); no file was left */
    CAMERA_EV_CODE,       /* a code was decoded: camera_code() */
    CAMERA_EV_ERROR,      /* the module reported a problem: camera_error() */
} camera_ev_t;

typedef void (*camera_listener_t)(camera_ev_t ev);

/* Memory camera_open() needs for a viewfinder of up to w x h. */
size_t camera_mem_size(int w, int h);

/* Starts a session (sends HELLO). mem: camera_mem_size() bytes, kept until camera_close(). */
void camera_open(void *mem, size_t cap, camera_listener_t fn);
void camera_close(void); /* stops the viewfinder and scanning; a photo in progress is dropped */
bool camera_ready(void); /* INFO has arrived */
const cam_info_t *camera_info(void);

/* The viewfinder at w x h (within the memory given), or off with w = 0. */
bool camera_preview(int w, int h);
const uint8_t *camera_frame(int *w, int *h); /* 1 bit per pixel, 1 = black */

void camera_scan(bool on);
/* The last decoded code's text (NUL-terminated) and symbology (CAM_SYM_*). */
const char *camera_code(int *len, int *sym);

/* Takes a photo into path (power-safe: the file appears only when complete and its CRC
 * matches). Returns false if one is already being taken or the module is not ready. */
bool camera_capture(const char *path, int w, int h, int quality);
bool camera_busy(void); /* a photo is being taken */
int camera_photo_percent(void);
const char *camera_error(void);

void camera_handle(const evt_t *e); /* EVT_EXP / HAL_EXP_EV_UART from the app */

#endif
