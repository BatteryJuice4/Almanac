/*
 * mime.h — reading and writing e-mail messages (RFC 5322, MIME RFC 2045–2049, encoded words
 * RFC 2047, format=flowed RFC 3676) for Mail (docs/mail.md).
 *
 * Reading works on a message held in memory (the caller reads the .eml file, or its first
 * part, into a buffer). Nothing is allocated; every result goes into the caller's buffers
 * and is cut to fit. Text comes out as UTF-8 with "\n" line ends; folding it to ASCII for
 * the screen is the reader's job (apps/reader/reader_text.h).
 *
 * Writing streams a new text/plain message into an fs_writer_t.
 */
#ifndef PDA_OS_MIME_H
#define PDA_OS_MIME_H

#include <stdbool.h>
#include <stdint.h>

#include "os/fs.h"

/* ---- Header fields ---- */

/* Offset of the body: just after the blank line that ends the header (n if there is none). */
int mime_body_start(const char *m, int n);

/* The first header field called `name` (case ignored), unfolded, spaces trimmed, still
 * encoded. Returns its length (cut to cap - 1), or -1 when there is no such field. */
int mime_header(const char *m, int n, const char *name, char *out, int cap);

/* Decodes RFC 2047 encoded words ("=?UTF-8?Q?...?=") in a header value into UTF-8;
 * unencoded 8-bit bytes are taken as UTF-8 if valid, else as Windows-1252. Returns the
 * length written (cut to cap - 1). */
int mime_decode_words(const char *in, char *out, int cap);

/* Next address of an address list ("Ann <a@x.org>, b@y.org, \"Smith, Bob\" <b@z>"),
 * starting at *p; moves *p past it. Group syntax ("team: a@x, b@y;") gives its members.
 * name: the display name, decoded (may be ""); email: "local@domain". False at the end. */
bool mime_addr_next(const char **p, char *name, int ncap, char *email, int ecap);

/* "Ann Smith" for "Ann Smith <ann@x.org>", "ann@x.org" when there is no name. The first
 * address of the list only. */
void mime_addr_display(const char *list, char *out, int cap);

/* RFC 5322 date ("Fri, 4 Dec 2026 10:42:00 -0500", also the old zone names and a missing
 * weekday or seconds) to UTC seconds. False if it can't be read. */
bool mime_parse_date(const char *s, int64_t *utc);
/* "Fri, 05 Dec 2026 09:30:00 +0100" for a UTC time shown at `offset_min` from UTC. */
void mime_format_date(int64_t utc, int offset_min, char *out, int cap);

typedef struct {
    char from[96]; /* display form of the first From address */
    char from_addr[96];
    char subject[160]; /* decoded */
    char message_id[128];
    int64_t date; /* UTC; 0 when missing or unreadable */
} mime_summary_t;

/* The fields a list shows. Returns 0, or -1 if `m` has no header at all. */
int mime_summary(const char *m, int n, mime_summary_t *s);

/* ---- Body ---- */

#define MIME_ATTACH_MAX 8

typedef struct {
    char name[64]; /* decoded file name, or "" */
    char type[48]; /* "image/jpeg" */
    uint32_t size; /* bytes once decoded (approximate for base64) */
} mime_attach_t;

typedef struct {
    int len;         /* bytes of text written */
    bool html;       /* the text was made from an HTML part */
    bool truncated;  /* the buffer was too small for all of it */
    bool cut;        /* the message itself ended early (a partial download) */
    int n_attach;    /* attachments listed (at most MIME_ATTACH_MAX) */
    int more_attach; /* attachments not listed */
    mime_attach_t attach[MIME_ATTACH_MAX];
} mime_body_t;

/* The text of a message: the first text/plain part, or with none the first text/html part
 * turned into plain text; other parts are listed as attachments. Writes UTF-8 into out
 * (NUL-terminated) and returns its length. From HTML: headings, paragraphs and lists
 * ("- ", "1. ") as lines, images' alt text in [brackets], hidden elements (style
 * display:none and the like: newsletters' preheaders) and tracking pixels left out, and
 * links that are not their own address numbered after their text ("[1]") and listed under
 * a "---" line at the end, without their utm_ tracking parameters. */
int mime_body(const char *m, int n, char *out, int cap, mime_body_t *b);
/* The same, with emphasis in the text from HTML: _italic_ (<em>, <i>, <cite>) and **bold**
 * (<b>, <strong>, headings), literal * _ \ escaped with \; each line starts plain (the
 * reader's marks, apps/reader/reader_text.h). For showing, not for quoting in a reply. */
int mime_body_marks(const char *m, int n, char *out, int cap, mime_body_t *b);

/* ---- Writing ---- */

typedef struct {
    const char *from;        /* "Ann <ann@x.org>" */
    const char *to, *cc;     /* address lists, may be NULL or "" */
    const char *bcc;         /* kept as a Bcc: field; the SMTP client sends it in the
                                envelope and leaves the field out */
    const char *subject;     /* UTF-8 */
    const char *in_reply_to; /* "<id>", or NULL */
    const char *references;  /* NULL, or the space-separated ids */
    const char *text;        /* UTF-8, "\n" line ends */
    int64_t date;            /* UTC */
    int offset_min;          /* the local zone's offset at `date` */
    uint32_t rand[2];        /* for the Message-ID */
} mime_out_t;

/* Writes a complete message. `id_out` (may be NULL) receives its Message-ID. */
void mime_write(fs_writer_t *w, const mime_out_t *o, char *id_out, int id_cap);

/* "Re: subject" (or "Fwd: "), without adding a second "Re:". */
void mime_reply_subject(const char *subject, const char *prefix, char *out, int cap);

#endif /* PDA_OS_MIME_H */
