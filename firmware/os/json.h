/*
 * json.h — a small pull reader and writer helpers for the JSON files the OS keeps
 * (settings, to-dos). No allocation, no tree: the caller walks the text in order.
 *
 *   json_t j; json_init(&j, text, len);
 *   if (json_obj_begin(&j)) {
 *       char key[16];
 *       while (json_obj_key(&j, key, sizeof key)) {
 *           if (!strcmp(key, "n")) json_get_int(&j, &n); else json_skip(&j);
 *       }
 *   }
 *   if (j.err) ... malformed
 *
 * Strings are UTF-8; \uXXXX escapes above 0x7F are decoded to UTF-8. Numbers are
 * integers (a fraction or exponent is a type error for json_get_int).
 */
#ifndef PDA_OS_JSON_H
#define PDA_OS_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "os/fs.h"

typedef struct {
    const char *p, *end;
    bool err;
    uint8_t depth;  /* open containers */
    uint32_t first; /* bit d-1: container at depth d has no element read yet */
} json_t;

typedef enum { JSON_NONE, JSON_OBJ, JSON_ARR, JSON_STR, JSON_NUM, JSON_BOOL, JSON_NULL } json_type_t;

void json_init(json_t *j, const char *text, size_t len);
json_type_t json_peek(json_t *j);

/* Containers. *_begin consumes the opening bracket (false + err if absent).
 * json_obj_key reads the next key and its ':'; false at the closing brace.
 * json_arr_next is true if another element follows; false at the closing bracket. */
bool json_obj_begin(json_t *j);
bool json_obj_key(json_t *j, char *key, size_t cap);
bool json_arr_begin(json_t *j);
bool json_arr_next(json_t *j);

/* Values. On a type mismatch they set err and skip the value. Strings longer than
 * cap - 1 are cut (not an error). */
bool json_get_str(json_t *j, char *out, size_t cap);
bool json_get_int(json_t *j, int32_t *out);
bool json_get_u32(json_t *j, uint32_t *out); /* 0 .. 4294967295 (IMAP UIDs) */
bool json_get_bool(json_t *j, bool *out);
/* A number with a fraction, as an integer scaled by 10^decimals and rounded half away
 * from zero: decimals 1 reads 5.96 as 60 and -0.25 as -3. Exponents (1e3) are read too.
 * No floating point (the firmware's FPU is single precision). */
bool json_get_dec(json_t *j, int decimals, int32_t *out);
void json_skip(json_t *j);

/* True once only whitespace remains (call after the top-level value). */
bool json_at_end(json_t *j);

/* Writes s as a quoted, escaped JSON string. */
void json_write_str(fs_writer_t *w, const char *s);

#endif /* PDA_OS_JSON_H */
