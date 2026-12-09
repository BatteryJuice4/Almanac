/*
 * macro_fmt.h — the lines of a macro file (os/macro.c records and plays them; the Macros
 * app lists and edits them). Plain text, one step a line, '#' starts a comment outside
 * quotes (format agreed with the user 2026-12-09, docs/decisions.md):
 *
 *   almanac-macro 1          the first line: the format and its version
 *   name Shopping memo       the macro's name
 *   app memo                 open an app by its name
 *   in memo "Memo Pad"       check that this app and screen (form title) are showing
 *   control 7                tap control 7 of the screen (a field: put the cursor in it)
 *   row 12 3 [1]             row 3 of list or table 12 (a table's column after it), or
 *                            item 3 of popup 12's open list
 *   type "Shopping\nmilk"    typed text (\n, \t, \b, \" and \\ inside the quotes)
 *   menu "Record" "New Memo" a menu item, by its menu and its label
 *   key home                 a hardware or silkscreen button (evt_key_name)
 *   pen 40,80 42,85 60,90    a raw stroke, when no meaning fits (drawing)
 *   wait 1500                milliseconds; kept only for "play at recorded speed"
 *
 * A comment after a step is its note: the recorder writes a control's label or a row's
 * text there ("control 3  # New"), for people and the Macros app's list; playback ignores
 * it.
 *
 * No allocation; nothing here touches the HAL.
 */
#ifndef PDA_OS_MACRO_FMT_H
#define PDA_OS_MACRO_FMT_H

#include <stdbool.h>
#include <stdint.h>

#define MACRO_VERSION  1
#define MACRO_TEXT_MAX 240 /* a type step's text, a title, a name */
#define MACRO_WORD_MAX 48  /* an app's name, a menu's title, a key's name */
#define MACRO_PEN_MAX  32  /* points in a raw stroke */
#define MACRO_LINE_MAX (2 * MACRO_TEXT_MAX + 64)

typedef enum {
    MACRO_NONE, /* a blank or comment line */
    MACRO_HEADER,
    MACRO_NAME,
    MACRO_APP,
    MACRO_IN,
    MACRO_CONTROL,
    MACRO_ROW,
    MACRO_TYPE,
    MACRO_MENU,
    MACRO_KEY,
    MACRO_PEN,
    MACRO_WAIT,
} macro_kind_t;

typedef struct {
    macro_kind_t kind;
    char word[MACRO_WORD_MAX + 1]; /* app, menu title, key name */
    char text[MACRO_TEXT_MAX + 1]; /* form title, typed text, menu item, name */
    int id, row, col;              /* col -1: none; header: id = version; wait: id = ms */
    int npts;
    int16_t px[MACRO_PEN_MAX], py[MACRO_PEN_MAX];
    char note[MACRO_WORD_MAX + 1]; /* the comment after it, or "" */
} macro_step_t;

/* Reads one line (without its '\n'). False if it is not a step this version knows. */
bool macro_parse(const char *line, macro_step_t *out);
/* Writes one line, no '\n'. Returns its length, or -1 if it does not fit `cap`. */
int macro_format(const macro_step_t *s, char *out, int cap);
/* Does the screen's title `now` match the recorded one? Titles with digits in them (a
 * date, a time) are not compared: the app alone is checked then. */
bool macro_title_matches(const char *recorded, const char *now);
/* A short description of a step for the Macros app's list ("Type “milk”"). */
void macro_describe(const macro_step_t *s, char *out, int cap);

#endif
