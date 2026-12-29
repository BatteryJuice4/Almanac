/*
 * fs.h — file helpers on top of the storage HAL: whole-file reads, line reading, and
 * power-safe writes.
 *
 * Every write of user data goes through fs_writer_t: it writes "<path>~" and renames it
 * over <path> on commit, so a power cut leaves either the old file or the new one.
 *
 * Internal flash (/flash) holds only OS files (FS_SETTINGS). Everything of the user's is
 * on the microSD card under FS_CARD_DIR, the folder a PC sees over USB sync:
 *   memos/NNNN.md   Memo Pad, one Markdown file per memo      (open formats, CLAUDE.md §4)
 *   todo.json       To Do List
 *   datebook.ics    Date Book
 *   contacts.vcf    Address Book
 *   sketches/NNNN.png  Sketch Pad, one PNG picture per sketch (apps/sketch/sketch_db.h)
 *   expenses.csv    Expenses (apps/expense/expense_db.h); export/ holds CSV exports
 *   air.csv         Air's log (apps/air/air_log.h)
 *   tracks/         GPS tracks, one GPX file per recording (os/gpx.h, docs/gps.md)
 *   voice/          voice memos, one WAV file per recording (os/wav.h, docs/audio.md)
 *   music/          the user's music, MP3 / Opus / WAV, in any folders (os/media.h, docs/music.md)
 *   podcasts/       podcast episodes; .positions.txt keeps where each was left (docs/music.md)
 *   radio/presets.json  the radio's stations (os/radio.h, docs/radio.md)
 *   sounds/         the user's own alert sounds, WAV files (os/alertsnd.h, docs/alert-sounds.md)
 *   sms/messages.jsonl  text messages, one JSON line each (os/cell.h, docs/cellular.md)
 *   calls/calls.jsonl   a phone's calls, one JSON line each (os/call.h, docs/phone.md)
 *   books/          Reader's books (.txt .md .epub .html); books/bookmarks/<book>.json their
 *                   places; books/.cache/ EPUB / HTML books as text (a cache, docs/reader.md)
 * Private records (os/priv.h): CLASS:PRIVATE in .ics / .vcf, "private": true in
 * todo.json, a first line "<!-- private -->" in a memo.
 *   apps/<id>.pda/  installed apps (os/pkg.h)
 *   apps/.origins.json  the app store source each app came from (os/store.h)
 *   apps/.status.txt    apps' icons for the launcher's title row (os/statusbar.h)
 *   appdata/<id>/   installed apps' own files
 *   launcher.json   the launcher's categories (apps/launcher/launcher_db.h)
 *   remotes/        IR Remote
 *   templates/      Memo Pad's and Date Book's templates (os/templates.h)
 *   calendars/      Date Book's subscriptions: subscriptions.json and each calendar as
 *                   downloaded, <id>.ics (apps/datebook/dbk_sub.h); .cache/calendars/ their dates
 *   trash/          deleted records, kept 30 days (apps/trash/trash.h)
 *   backup/         nightly copies of the small files, the last seven (os/backup.h)
 *   contacts.vcf.new, datebook.ics.new  changes not in the file yet (os/late.h)
 *   .index/         indexes of contacts.vcf and datebook.ics (os/dbindex.h): a cache,
 *                   rebuilt when missing or out of date; safe to delete
 *   .cache/weather.json  Weather's last forecast (os/weather.h): a cache, safe to delete
 */
#ifndef PDA_OS_FS_H
#define PDA_OS_FS_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"

#define FS_CARD_DIR    "/sd/PDA"
#define FS_DATA_DIR    FS_CARD_DIR
#define FS_APPDATA_DIR FS_CARD_DIR "/appdata" /* installed apps' private files, by app id */
#define FS_SETTINGS    "/flash/settings.json"

/* Creates `path` and any missing parents. 0 on success (also if it exists). */
int fs_mkdirs(const char *path);
/* True if `path` is a file directly inside folder `dir`; its name goes to name (cap). */
bool fs_in_dir(const char *path, const char *dir, char *name, int cap);

/*
 * Reads a whole file into buf and NUL-terminates it. Returns the length, or a negative
 * HAL_FS_E* code. A file that does not fit returns HAL_FS_ENOSPC (buf holds the start).
 */
int fs_read_file(const char *path, char *buf, int cap);

bool fs_exists(const char *path);

/* ---- Line reader ---- */
typedef struct {
    int fd;
    int pos, len;
    uint32_t at; /* where in the file the bytes in hand end */
    char *big;   /* fs_reader_use(): read into this instead of buf */
    int big_cap;
    char buf[256];
} fs_reader_t;

int fs_reader_open(fs_reader_t *r, const char *path);
/* Reads into `buf` (which must stay until the file is closed): a real card gives a long run
 * of sectors much faster than the same ones singly. For big files; right after opening. */
void fs_reader_use(fs_reader_t *r, char *buf, int cap);
/* Where the next line starts, and going on from there. */
uint32_t fs_reader_tell(const fs_reader_t *r);
bool fs_reader_seek(fs_reader_t *r, uint32_t offset);
/* Next line without its "\n" / "\r\n". Long lines are cut to cap - 1 (rest dropped).
 * Returns the length, or -1 at end of file. */
int fs_reader_line(fs_reader_t *r, char *out, int cap);
void fs_reader_close(fs_reader_t *r);

/* ---- Power-safe writer ---- */
typedef struct fs_writer {
    int fd;
    int err; /* first error, 0 if none */
    int n;   /* bytes buffered */
    uint32_t total; /* bytes put so far (where the next byte lands in the file) */
    char path[HAL_FS_PATH_MAX];
    char buf[256];
    char *mem; /* memory writer (fs_writer_open_mem): the target, else NULL */
    int mem_cap, mem_len;
    bool late; /* os/late.h: path is the .new file beside the real one */
} fs_writer_t;

int fs_writer_open(fs_writer_t *w, const char *path);
void fs_writer_put(fs_writer_t *w, const char *data, int len);
void fs_writer_puts(fs_writer_t *w, const char *s);
void fs_writer_printf(fs_writer_t *w, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void fs_writer_flush(fs_writer_t *w); /* what is buffered into the file */
/* Flushes, closes, and replaces the target. Returns 0 or the first error (the old file
 * is then left untouched). */
int fs_writer_commit(fs_writer_t *w);
void fs_writer_abort(fs_writer_t *w);

/* A writer into memory instead of a file, so code that writes records to files can also
 * write one into a buffer (beaming). Running out of room is an error (HAL_FS_ENOSPC). */
void fs_writer_open_mem(fs_writer_t *w, char *out, int cap);
int fs_writer_mem_end(fs_writer_t *w); /* the length written, or the first error */

/* Copies the whole file at `path` into w. Returns its last byte (so the caller can add a
 * missing line break; '\n' for an empty file), or an error (HAL_FS_ENOENT if absent). */
int fs_writer_copy_file(fs_writer_t *w, const char *path);

/* Writes a whole file power-safely. */
int fs_write_file(const char *path, const char *data, int len);

#endif /* PDA_OS_FS_H */
