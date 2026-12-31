/*
 * tr.h — the system's own screens in the user's language (docs/unicode.md, "The system").
 *
 * The English text in the code is the key; assets/lang/strings.tsv has a column per language
 * and tools/trconv.py makes assets/gen/tr_table.c of it. A text without a translation shows
 * in English. Card apps bring their own text (lang.h).
 *
 * The toolkit's text functions (ui/font.h) translate by themselves every text that is a
 * constant of the firmware (hal_is_const): titles, labels, buttons, menus, "ui_text_draw(...,
 * "Today", ...)". So code needs tr() only where it builds a text:
 *     snprintf(buf, sizeof(buf), tr("%d of %d"), i, n);
 * What the user wrote is in RAM and never translated, also if it is the same word. Never put
 * a translated text in a file, or compare with one.
 */
#ifndef PDA_OS_TR_H
#define PDA_OS_TR_H

#include <stdbool.h>
#include <stdint.h>

/* English text in, the user's language out; s itself if there is no translation. */
#if defined(__GNUC__)
__attribute__((format_arg(1)))
#endif
const char *tr(const char *s);
/* The same, but only for constants of the firmware (for the toolkit). */
const char *tr_fixed(const char *s);

/* The words for a device worked with keys, of a hint that speaks of the pen (tr() does it). */
const char *tr_for_keys(const char *s);

/* The user's languages changed (or were read at the start). */
void tr_refresh(void);
/* The tag of the language the system shows ("en", "de", ...). */
const char *tr_language(void);

/* Whether s is a translation tr() gave (in the language shown now). */
bool tr_ours(const char *s);

/* The table (generated). Each language's texts are one block, packed (raw DEFLATE) and
 * unpacked into PSRAM (hal_tr_area) when the language is chosen; a text is an offset in its
 * language's block, 0 = no translation. Never keep a pointer tr() gave past a change of
 * language: the block is unpacked over the last one. */
#define TR_TEXT_MAX (152u * 1024u) /* the biggest block (trconv.py checks it) */
extern const uint8_t tr_packed[];
extern const uint32_t tr_pack_at[];   /* [language], and the end */
extern const uint32_t tr_text_size[]; /* [language]: the block unpacked */
extern const int tr_count, tr_lang_count;
extern const char *const tr_langs[]; /* "de", "es", ... */
extern const char *const tr_keys[];  /* sorted (strcmp) */
extern const uint32_t tr_at[];       /* [key * tr_lang_count + language] */

/* For tools: called with each fixed text shown without a translation (the simulator's
 * PDA_TR_LOG); NULL on the device. */
extern void (*tr_log)(const char *s, bool fixed);

#endif
