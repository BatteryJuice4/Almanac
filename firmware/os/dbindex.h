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
 *
 * When the device itself appends records to the source (a beam), it adds a small record
 * to the end of the index with the source's new stamp (dbx_appended): the index then
 * still matches, and the database reads only the new records. Nothing is guessed: a file
 * changed by anything else never matches.
 *
 * A copy of each index is also kept in memory (hal_index_cache(), PSRAM) when it is
 * saved or read, under the same rules, so reopening an app does not read the card again.
 * The oldest copy goes when the area is full; a copy is used only while its file exists.
 *
 * Writing a big index takes longer than anything the user waits for, and nothing is lost
 * without it, so dbx_save_later() only keeps the copy: the OS writes the file from it, a
 * piece at a time, once the device has been left alone for a moment (dbx_tick), and
 * before it turns off or hands the card to a computer (dbx_flush).
 */
#ifndef PDA_OS_DBINDEX_H
#define PDA_OS_DBINDEX_H

#include <stdbool.h>
#include <stdint.h>

#include "os/fs.h"

#define DBX_DIR       FS_DATA_DIR "/.index"
#define DBX_PARTS_MAX 8
#define DBX_EDGE      4096 /* bytes at each end of the source covered by the stamp */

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
    uint32_t grown_from; /* 0, or: records were appended (dbx_appended); the parts
                            cover the source's first grown_from bytes */
    /* (dbindex.c's own) */
    struct mem_ent *mem, *fill; /* the copy read from, or being filled from the file */
    uint32_t off;
    dbx_stamp_t fill_st;
    uint32_t fill_base, fill_ext;
} dbx_reader_t;

/* The stamp of `src`. 0, or HAL_FS_E* (HAL_FS_ENOENT: there is no file). */
int dbx_stamp(const char *src, dbx_stamp_t *out);

/* Writes the index `name` (e.g. "contacts") for a source with stamp `st`. 0 or HAL_FS_E*. */
int dbx_save(const char *name, uint32_t tag, const dbx_stamp_t *st, const dbx_part_t *parts, int n);

/* The same, but the file is written later (dbx_tick, dbx_flush), if there is room for the
 * copy in memory. Only for a source with a real stamp: until then the old file is there. */
int dbx_save_later(const char *name, uint32_t tag, const dbx_stamp_t *st, const dbx_part_t *parts,
                   int n);
/* Files still to be written? dbx_tick() writes a piece (8 KB), dbx_flush() all of them. */
bool dbx_pending(void);
/* The memory copies' area lent to the voice reading aloud (os/speech.c): copies not yet on the
 * card are written first, and until dbx_unlend indexes are read from the card. NULL if it is
 * lent already or missing. */
void *dbx_lend(size_t *size);
void dbx_unlend(void);
void dbx_tick(void);
void dbx_flush(void);

/* The parts of the index `name` where they are in memory (read from the card if need be),
 * checked: parts[i] and lens[i]. Only until the next dbx_ call. False: no index for this
 * source, records were appended to it, not n parts, or no room. */
bool dbx_map(const char *name, uint32_t tag, const dbx_stamp_t *st, const void **parts,
             uint32_t *lens, int n);

/* Opens the index `name` if it has this tag and describes the source's stamp `st`. 0
 * (then read each part in order, r->lens[i] bytes, with dbx_read) or HAL_FS_E* (no
 * index, or an out-of-date one). */
int dbx_open(dbx_reader_t *r, const char *name, uint32_t tag, const dbx_stamp_t *st);
/* Reads the next part (len must be its length; buf NULL: only into the copy in memory). 0 or
 * HAL_FS_E*. */
int dbx_read(dbx_reader_t *r, void *buf, uint32_t len);
/* Closes it. True if every part was read and the CRC matched. */
bool dbx_close(dbx_reader_t *r);

/* Records that bytes were appended to `src` (whose stamp was `before`): if the index
 * matched `before`, it now matches the longer file, with grown_from set; otherwise it is
 * removed. */
void dbx_appended(const char *name, uint32_t tag, const dbx_stamp_t *before, const char *src);

/* A source was written again with the same contents (os/late.h): copies in memory for the
 * stamp `was` are for `now`. */
void dbx_moved(const dbx_stamp_t *was, const dbx_stamp_t *now);
/* DBX_SCRATCH bytes nobody keeps anything in, from the same area, for copying files in big
 * pieces; NULL if the area is small. */
#define DBX_SCRATCH (8 * 1024)
uint8_t *dbx_scratch(void);

/* Removes the index `name` (file and copy in memory). */
void dbx_drop(const char *name);

/* Forgets every copy in memory (they are refilled from the files). */
void dbx_forget(void);

#endif
