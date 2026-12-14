/*
 * appset.h — card apps' settings pages (pda.h revision 19; docs/decisions.md 2026-12-08).
 *
 * A card app describes its page in manifest.json, as "settings": an array of up to
 * APPSET_MAX items, each {"key", "label", "type", ...}:
 *   "heading"                       a bold line, no value (no key needed)
 *   "switch"  "default": bool
 *   "choice"  "items": [up to 8 names], "default": index (0-based)
 *   "number"  "min", "max", "default" (whole numbers)
 *   "text"    "max" (characters, up to APPSET_TEXT_MAX), "default": string
 * Settings ▸ App Settings draws the page without starting the app; the app reads the values
 * (pda_setting_int/text), may set them, and may open the same page itself
 * (pda_settings_open). Values live in PDA/appdata/<id>/settings.json:
 *   {"key": true, "other": 2, "name": "text"}
 * A value missing or out of range reads as the default.
 */
#ifndef PDA_OS_APPSET_H
#define PDA_OS_APPSET_H

#include <stdbool.h>
#include <stdint.h>

#include "os/json.h"

#define APPSET_MAX          10
#define APPSET_KEY_MAX      23
#define APPSET_LABEL_MAX    31
#define APPSET_ITEMS        8
#define APPSET_ITEM_MAX     19
#define APPSET_TEXT_MAX     47
#define APPSET_MANIFEST_MAX 4096 /* manifest.json, settings and all */

typedef enum {
    APPSET_HEADING,
    APPSET_SWITCH,
    APPSET_CHOICE,
    APPSET_NUMBER,
    APPSET_TEXT
} appset_kind_t;

typedef struct {
    char key[APPSET_KEY_MAX + 1];
    char label[APPSET_LABEL_MAX + 1];
    uint8_t kind; /* appset_kind_t */
    uint8_t nitems;
    int32_t def, min, max; /* text: max = most characters */
    int32_t value;         /* switch 0/1, choice index, number */
    char def_text[APPSET_TEXT_MAX + 1];
    char text[APPSET_TEXT_MAX + 1];
    char items[APPSET_ITEMS][APPSET_ITEM_MAX + 1];
} appset_item_t;

/* The manifest buffer (PSRAM when there is some), shared with os/pkg.c: UI task only. */
char *appset_manifest_buf(int *cap);
/* Reads the "settings" array at the JSON value under j (os/pkg.c and below); returns how
 * many items, 0 for none, -1 if it is malformed. out may be NULL (just counting). */
int appset_parse(json_t *j, appset_item_t *out, int max);

/* The app's page and values, loaded (and kept until another app's are asked for). NULL
 * if it has no settings. */
const appset_item_t *appset_items(const char *id, int *count);
const appset_item_t *appset_find(const char *id, const char *key);
int appset_set_int(const char *id, const char *key, int32_t v);         /* PDA_OK / PDA_E_* */
int appset_set_text(const char *id, const char *key, const char *text); /* PDA_OK / PDA_E_* */
/* The page, as a modal dialog titled with the app's name. True if a value changed (and
 * was saved). */
bool appset_dialog(const char *id, const char *title);
void appset_forget(void); /* drop what is loaded (the card went, an app was deleted) */

#endif
