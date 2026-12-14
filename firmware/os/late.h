/*
 * late.h — saving a small change to a big file without writing the file again.
 *
 * The address book, the date book and the expenses are one standard file each (contacts.vcf,
 * datebook.ics, expenses.csv). Writing a big one takes a second or more, nearly all of it copying what
 * did not change. Instead the save writes "<file>.new" beside it: the new text, and a list
 * of which parts of the old file and of the new text make up the file. That takes a few
 * ms, and it is as power-safe as writing the file itself. Reading goes through late_open(),
 * which shows the file as it will be. The file itself is written from the two a piece at a
 * time once the device is left alone (late_tick), and before anything else gets to see it:
 * the computer (USB Sync), turning off, a backup, the Files app (late_settle).
 *
 * Rules: code that reads one of these files uses late_open() / late_read() / late_seek() /
 * late_close() (vtext.h, find.h and dbindex.h do), or calls late_settle() first. Only files of
 * 64 KB and more are saved this way; small ones are written as always.
 *
 * The .new file ends with the stamp (size, time, CRC of both ends) of the file it belongs
 * to. If that file has been changed by something else meanwhile, the changes cannot be put
 * in: the .new file is kept as "<file>.unsaved" and late_conflict() says so once. A card
 * taken out of a running device within seconds of a change is the only way there.
 *
 * File: the new text; the parts (offset and length, 8 bytes each; offset's top bit: in the
 * new text); then LATE_FOOT bytes: "ALMNEW1\0", the number of parts, the old file's stamp,
 * the new file's, a CRC-32 of the parts and of the footer before it. All little-endian.
 */
#ifndef PDA_OS_LATE_H
#define PDA_OS_LATE_H

#include <stdbool.h>
#include <stdint.h>

#include "os/fs.h"

#define LATE_MIN   (64 * 1024) /* smaller files are written whole */
#define LATE_PARTS 64
#define LATE_TEXT  (64 * 1024) /* more new text than this: the whole file is written */

/* Saving this way on or off (off at first: the desktop app writes whole files). Reading
 * works either way. Starting the OS turns it on. */
void late_enable(bool on);

/* As hal_fs_open (reading), read, seek and close, for any path. */
int late_open(const char *path);
int late_read(int fd, void *buf, int len);
int32_t late_seek(int fd, uint32_t off);
int late_close(int fd);
/* As hal_fs_stat. */
int late_stat(const char *path, hal_fs_entry_t *out);

/* Opens a writer for `path`, which keeps parts of the old file copied with late_copy() as
 * parts. Otherwise as fs_writer_open(); fs_writer_commit() as always. */
int late_writer_open(fs_writer_t *w, const char *path);
/* Takes [off, off + len) of the file open as fd over into w without copying it. False: it
 * is not that kind of writer (copy the bytes). */
bool late_copy(fs_writer_t *w, int fd, uint32_t off, uint32_t len);

/* Files still to be written? late_tick() writes a piece. */
bool late_pending(void);
void late_tick(void);
/* Writes `path` (NULL: all of them) now. 0 or HAL_FS_E*. */
int late_settle(const char *path);
/* The name of a file whose changes could not be put in, once; else NULL. */
const char *late_conflict(void);

/* fs.c's own hooks. */
void late_writer_opening(const char *path);
void late_writer_finish(fs_writer_t *w);
void late_writer_done(const fs_writer_t *w);

#endif
