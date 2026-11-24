/*
 * dbindex.h — index files: what a database keeps in memory about a large file (where
 * each record starts, names, dates), saved on the card so the app opens without reading
 * the whole file again.
 *
 * An index lives in FS_DATA_DIR/.index/<name>.idx. It is only a cache: it holds the
 * source file's stamp (size, change time, and a CRC-32 of its first and last 4 KB) and
 * is used only while the source still has that stamp; otherwise the database reads the
 * source and writes a new index. Deleting the folder is always safe.
 *
 * The file: a header ("ALMIDX1", the database's layout tag, the stamp, the parts'
 * lengths), the parts, then a CRC-32 of the parts. The layout tag (a version, the record
 * size and pointer size) keeps an index written by another build or computer from being
 * misread: it is rebuilt instead.
 */
#ifndef PDA_OS_DBINDEX_H
#define PDA_OS_DBINDEX_H

#include <stdbool.h>
#include <stdint.h>

#include "os/fs.h"

#define DBX_DIR       FS_DATA_DIR "/.index"
#define DBX_PARTS_MAX 8

/* A layout tag from a version and the record's size (and the pointer size). */
#define DBX_TAG(version, rec_size) \
    (((uint32_t)(version) << 24) | ((uint32_t)sizeof(void *) << 16) | (uint32_t)(rec_size))

typedef struct {
    uint32_t size, mtime, head, tail;
} dbx_stamp_t;

typedef struct {
    const void *data;
    uint32_t len;
} dbx_part_t;

typedef struct {
    int fd;
    int n, at;
    uint32_t lens[DBX_PARTS_MAX];
    uint32_t crc;
    uint32_t grown_from; /* 0, or: the source has only grown since; the index covers
                            its first grown_from bytes (records appended after it) */
} dbx_reader_t;

/* The stamp of `src`. 0, or HAL_FS_E* (HAL_FS_ENOENT: there is no file). */
int dbx_stamp(const char *src, dbx_stamp_t *out);

/* Writes the index `name` (e.g. "contacts") for a source with stamp `st`. 0 or HAL_FS_E*. */
int dbx_save(const char *name, uint32_t tag, const dbx_stamp_t *st, const dbx_part_t *parts, int n);

/* Opens the index `name` if it has this tag and stamp `st` of `src`. 0 (then read each
 * part in order, r->lens[i] bytes, with dbx_read) or HAL_FS_E* (no index, or an
 * out-of-date one). If the source has only had bytes added at its end since (a record
 * appended by a beam or a sync), it opens too, with r->grown_from set. */
int dbx_open(dbx_reader_t *r, const char *name, uint32_t tag, const char *src, const dbx_stamp_t *st);
/* Reads the next part (len must be its length). 0 or HAL_FS_E*. */
int dbx_read(dbx_reader_t *r, void *buf, uint32_t len);
/* Closes it. True if every part was read and the CRC matched. */
bool dbx_close(dbx_reader_t *r);

/* Removes the index `name` (after the source changed in a way the database cannot
 * describe, e.g. a record appended by a beam). */
void dbx_drop(const char *name);

#endif
