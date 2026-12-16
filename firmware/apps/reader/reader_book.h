/*
 * reader_book.h — Reader's EPUB and HTML books: converted once into plain text the Reader
 * pages through like a .txt file (docs/reader.md).
 *
 * The text goes to the card's PDA/books/.cache/<book> and the book's title and chapters
 * to PDA/books/.cache/toc/<book>: {"v": 1, "size": N, "mtime": T, "title": "...",
 * "chapters": [{"at": 1234, "name": "..."}]} (byte offsets into the text). Both are a
 * cache: made again when missing, when the book changed (size or time) or when the
 * converter's version moves on; safe to delete. Bookmarks and the place are offsets into
 * the text, kept in PDA/books/bookmarks/ like a .txt book's.
 *
 * Text: paragraphs separated by a blank line, headings as "# ..." (drawn bold), list
 * items as "- ...", "* * *" for a rule, _italic_ and **bold** (literal * _ \ escaped
 * with \); entities decoded to UTF-8 (the Reader shows them
 * as ASCII). Chapters come from the table of contents (EPUB 2's NCX or EPUB 3's nav),
 * else from each file's first heading. Pictures, styles and links are left out.
 */
#ifndef PDA_APP_READER_BOOK_H
#define PDA_APP_READER_BOOK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RB_VERSION  2 /* 2: emphasis marks (_italic_, **bold**) */
#define RB_NAME     40  /* a chapter's name, with its NUL */
#define RB_TITLE    64
#define RB_MAX_CH   200
#define RB_WORK_SIZE (480u * 1024u) /* rb_convert's scratch memory */

enum {
    RB_OK = 0,
    RB_ENOTBOOK = -20, /* not an EPUB (no package file) */
    RB_EDRM = -21,     /* its text is encrypted (DRM) */
    RB_EEMPTY = -22,   /* no text found */
    RB_EWRITE = -23,   /* the card could not be written */
    /* or a ZIP_E* / INFLATE_E* code (os/zip.h) */
};

typedef struct {
    uint32_t at;
    char name[RB_NAME];
} rb_chapter_t;

typedef struct {
    char title[RB_TITLE]; /* "" if the book has none */
    rb_chapter_t ch[RB_MAX_CH];
    int nch;
} rb_toc_t;

/* Is this file name a book that needs converting (.epub, .htm, .html, .xhtml)? */
bool rb_needs_text(const char *name);

/* Converts the book at src into text at dst and fills toc. work: RB_WORK_SIZE bytes. */
int rb_convert(const char *src, const char *dst, rb_toc_t *toc, void *work, size_t work_n);

/* The table-of-contents file: written for the book's size and time; read back only if
 * they and the version match (false otherwise, or when missing). */
int rb_toc_save(const char *path, const rb_toc_t *toc, uint32_t size, uint32_t mtime);
bool rb_toc_load_buf(const char *path, rb_toc_t *toc, uint32_t size, uint32_t mtime, char *buf,
                     int cap); /* buf: room to read the file (RB_TOC_FILE_MAX) */
#define RB_TOC_FILE_MAX (RB_MAX_CH * (RB_NAME * 2 + 24) + RB_TITLE * 2 + 128)

/* Just the title, from the start of the file (the book list), if it is up to date. */
bool rb_toc_title(const char *path, uint32_t size, uint32_t mtime, char *title, int cap);

/* A short message for an rb_convert error. */
const char *rb_error_text(int err);

#endif
