/*
 * ir_db.h — IR remotes on the card: one JSON file per remote in PDA/remotes/.
 *
 *   {"name": "TV", "buttons": [
 *     {"label": "Power", "carrier": 38000, "nec": "0x20DF10EF",
 *      "raw": [9000, 4500, 560, 560, ...]}]}
 *
 * `raw` is the code as mark/space times in microseconds, starting with a mark, and is
 * what gets sent. `nec` is only present when the code is a NEC frame (ir_code.h); it is
 * for people reading the file. The file name is the remote's name + ".json".
 */
#ifndef PDA_APP_IR_DB_H
#define PDA_APP_IR_DB_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "os/fs.h"

#define IR_DIR         FS_CARD_DIR "/remotes"
#define IR_REMOTES_MAX 16
#define IR_NAME_MAX    15
#define IR_BUTTONS_MAX 24
#define IR_LABEL_MAX   11
#define IR_FILE_MAX    (24 * 1024) /* largest remote file read (app heap, while loading) */

#define IR_E_BAD  (-200) /* the file is not a remote */
#define IR_E_FULL (-201) /* no room for another button */

typedef struct {
    char label[IR_LABEL_MAX + 1];
    bool has_nec;
    uint32_t nec;
    uint16_t count; /* marks + spaces */
} ir_button_t;

typedef struct {
    char name[IR_NAME_MAX + 1];
    int count;
    ir_button_t buttons[IR_BUTTONS_MAX];
} ir_remote_t;

/* 1-15 letters, digits, spaces, '-' or '_'; no space at either end. */
bool ir_db_valid_name(const char *name);
/* Remote names on the card, sorted. Count, or a negative HAL_FS_* code. */
int ir_db_list(char (*names)[IR_NAME_MAX + 1], int cap);
/* 0, HAL_FS_EEXIST, or another negative code. */
int ir_db_create(const char *name);
int ir_db_delete(const char *name);
/* Labels and codes' summaries. 0 or a negative code. */
int ir_db_load(const char *name, ir_remote_t *out);
/* The index-th button's code. 0 or a negative code. */
int ir_db_code(const char *name, int index, hal_ir_code_t *out);
/* Adds a button, or replaces the one with the same label. 0, IR_E_FULL or an error. */
int ir_db_put(const char *name, const char *label, const hal_ir_code_t *code);
int ir_db_remove_button(const char *name, int index);

#endif /* PDA_APP_IR_DB_H */
