/*
 * sketch_db.h — Sketch Pad storage: one PNG picture per sketch in PDA/sketches/.
 *
 * Pictures are SKETCH_W x SKETCH_H, 4-bit indexed PNG whose palette is the panel's 8
 * colors, so any image viewer opens them. The device writes them with uncompressed
 * ("stored") deflate blocks and reads back only that kind: a sketch saved again by a
 * computer program (compressed) is listed but not opened (SKETCH_E_FORMAT). A tEXt chunk
 * "Creation Time" (local time, "YYYY-MM-DD HH:MM") gives the name shown in the list.
 * New files are NNNN.png with the next free number.
 */
#ifndef PDA_APP_SKETCH_DB_H
#define PDA_APP_SKETCH_DB_H

#include <stdbool.h>
#include <stdint.h>

#define SKETCH_DIR      "/sd/PDA/sketches"
#define SKETCH_W        240
#define SKETCH_H        200
#define SKETCH_BYTES    (SKETCH_W * SKETCH_H / 2) /* 2 pixels a byte, left one high */
#define SKETCH_MAX      500
#define SKETCH_E_FORMAT (-100) /* not a PNG this device can open */

/* Takes the list's memory from the app heap; call once in start(). */
bool sketch_db_init(void);
/* Scans the folder; returns the number of sketches. */
int sketch_db_load(void);
int sketch_db_count(void);
const char *sketch_db_name(int i);
/* "Nov 19, 9:00 am" from the creation time, else the file name. */
const char *sketch_db_label(int i);

/* Reads sketch i into pix (SKETCH_BYTES, panel color indexes). 0 or a negative error. */
int sketch_db_read(int i, uint8_t *pix);
/* Saves pix as sketch i, or as a new one if i < 0 (created now). Returns its index after
 * re-sorting; a blank (all white) picture deletes the sketch instead and returns -1. */
int sketch_db_save(int i, const uint8_t *pix);
int sketch_db_delete(int i);

bool sketch_blank(const uint8_t *pix);

#endif
