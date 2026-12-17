/*
 * vtext.h — content lines of iCalendar (RFC 5545, .ics) and vCard (RFC 2426 / 6350, .vcf).
 *
 * Both formats are lines of the form NAME;PARAM=value;...:VALUE, folded at 75 bytes by
 * starting continuation lines with a space or tab. The reader unfolds them and reports
 * where each logical line sits in the file (byte offsets), so a database can keep lines
 * it does not understand and copy them back byte for byte when it saves (vt_copy_t).
 *
 * The writer escapes text values and folds long lines without splitting a UTF-8
 * character.
 */
#ifndef PDA_OS_VTEXT_H
#define PDA_OS_VTEXT_H

#include <stdbool.h>
#include <stdint.h>

#include "os/fs.h"

/* ---- Reader ---------------------------------------------------------------------------- */

typedef struct {
    int fd;
    char io[256];
    int io_pos, io_len;
    uint32_t io_base; /* file offset of io[0] */
    bool eof;

    char *line; /* caller's buffer for one unfolded line */
    int cap;

    /* The current line. */
    uint32_t start, end; /* byte range in the file, folds and line break included */
    bool truncated;      /* longer than cap - 1: never interpret it, only copy it */
    bool bad;            /* no ':' */
    char *name;          /* upper case */
    char *params;        /* text between the first ';' and the ':' ("" if none) */
    char *value;
    bool sealed; /* the value was sealed (os/seal.h) and could not be opened: value is "" */
} vt_reader_t;

/* Opens `path` for reading. `line`/`cap` hold each unfolded line. 0 or HAL_FS_E*. */
int vt_open(vt_reader_t *r, const char *path, char *line, int cap);
/* Next logical line; false at the end of the file. Blank lines are skipped. */
bool vt_next(vt_reader_t *r);
/* Does the current line end in CRLF (true) or a bare LF (false)? True if unknown. */
bool vt_line_crlf(const vt_reader_t *r);
void vt_close(vt_reader_t *r);
/* Continues reading at byte `off` of the file (the start of a line). 0 or HAL_FS_E*. */
int vt_seek(vt_reader_t *r, uint32_t off);

/* True if the line is "BEGIN:<what>" / "END:<what>" (case-insensitive). */
bool vt_is_begin(const vt_reader_t *r, const char *what);
bool vt_is_end(const vt_reader_t *r, const char *what);

/* ---- Values ---------------------------------------------------------------------------- */

/* Value of parameter `key` (quotes removed). False if it is not there. */
bool vt_param(const char *params, const char *key, char *out, int cap);
/* True if TYPE= (any of its comma-separated values) or a bare vCard 2.1 parameter equals
 * `token`, ignoring case: vt_has_type("TYPE=work,voice", "WORK"), vt_has_type("HOME", ...). */
bool vt_has_type(const char *params, const char *token);

/* Unescapes a TEXT value (\n \N \\ \; \,). Returns the length, or -1 if it does not fit. */
int vt_unescape(const char *in, char *out, int cap);
/* Component `index` of a structured value (split on unescaped ';'), unescaped.
 * A missing component is "". Returns the length or -1 if it does not fit. */
int vt_component(const char *value, int index, char *out, int cap);

/* ---- Writer ---------------------------------------------------------------------------- */

typedef struct {
    fs_writer_t *w;
    int col;   /* bytes on the current physical line */
    bool seal; /* this value is gathered and sealed at vt_end (vt_seal_record) */
    char name[24];
    int len;
} vt_out_t;

/* Writing a private record with encryption on (os/seal.h): until vt_seal_record(false),
 * the values of properties other than the record's structure (UID, REV, CLASS, dates,
 * repeats, alarm triggers...) are written sealed. Reading opens them by itself
 * (vt_reader_t.sealed when it can't). */
void vt_seal_record(bool on);
/* Does property `name` (no parameters, upper case) stay open in a sealed record? */
bool vt_seal_keeps_open(const char *name);

/* Starts a line with `name` (which may include ";PARAMS"); then add the value. */
void vt_begin(vt_out_t *o, fs_writer_t *w, const char *name);
void vt_raw(vt_out_t *o, const char *s);  /* as is (folding only) */
void vt_text(vt_out_t *o, const char *s); /* TEXT escaping: \\ \; \, and newlines as \n */
void vt_end(vt_out_t *o);                 /* CRLF */

/* Whole lines: NAME:raw and NAME:escaped-text. */
void vt_put_raw(fs_writer_t *w, const char *name, const char *value);
void vt_put_text(fs_writer_t *w, const char *name, const char *text);

/* ---- Copying kept lines from the old file ---------------------------------------------- */

typedef struct {
    int fd;
    uint32_t pos;
    char *buf; /* (may be set after opening) room to copy more at once: a card reads and
                  writes many sectors in one command */
    int cap;
} vt_copy_t;

int vt_copy_open(vt_copy_t *c, const char *path);
/* Copies [off, off + len) of the old file to w (whole lines; a missing final line break
 * is added). Ranges in increasing order are read straight through. Returns 0 or an error. */
int vt_copy(vt_copy_t *c, fs_writer_t *w, uint32_t off, uint32_t len);
void vt_copy_close(vt_copy_t *c);
/* The same, line by line through the writer, for kept lines of a record being sealed or
 * opened (os/seal.h): values are opened as read and sealed again as vt_seal_record says.
 * Lines too long for line/cap, or sealed with a key not unlocked, are copied as they are. */
int vt_copy_lines(vt_copy_t *c, fs_writer_t *w, const char *path, uint32_t off, uint32_t len,
                  char *line, int cap);

#endif /* PDA_OS_VTEXT_H */
