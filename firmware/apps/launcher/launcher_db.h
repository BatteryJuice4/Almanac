/*
 * launcher_db.h — the launcher's categories: FS_DATA_DIR/launcher.json on the card.
 *
 *   {
 *     "categories": ["Games", "Work"],
 *     "apps": {
 *       "tiles": {"category": "Games", "seen": "2026-11-24T15:30:00Z"},
 *       "memo": {"category": "Work"}
 *     }
 *   }
 *
 * "categories" is the user's categories in their order. "apps" is keyed by app name (a
 * built-in app's os_app_t name, or an installed app's id): "category" is one of the
 * categories (missing or unknown = Unfiled), "seen" is when the device first listed an
 * installed app (UTC; the launcher's newest/oldest order). Other keys are ignored and are
 * not written back. "All" and "Unfiled" are not categories (the launcher's own views).
 *
 * If the file cannot be parsed, everything loads empty and launcher_db_writable() is
 * false: saving is refused, so a hand-edited file with a typo is never overwritten. With
 * no card, nothing can be saved either.
 *
 * No UI code: Almanac Desktop uses it too. Memory comes from the app heap.
 */
#ifndef PDA_APP_LAUNCHER_DB_H
#define PDA_APP_LAUNCHER_DB_H

#include <stdbool.h>
#include <stdint.h>

#define LAUNCHER_DB_FILE "/sd/PDA/launcher.json"
#define LDB_CAT_MAX      100 /* categories */
#define LDB_CAT_NAME_MAX 21  /* a category name, with its NUL */
#define LDB_APP_NAME_MAX 25  /* an app name, with its NUL */
#define LDB_UNFILED      (-1)

/* Loads the file, with room for `extra` more apps than it lists. False if there is no
 * memory for it (then nothing is loaded and nothing can be saved). */
bool launcher_db_load(int extra);
bool launcher_db_writable(void);
bool launcher_db_dirty(void);
/* Writes the file. 0 or a HAL_FS_E* code. */
int launcher_db_save(void);

int launcher_db_cat_count(void);
const char *launcher_db_cat_name(int cat);
/* The category with this name (ignoring case), or -1. */
int launcher_db_cat_find(const char *name);
/* Checks a new name for a category (`except`: the one being renamed, or -1). NULL if it
 * is fine, else why not (for the user). */
const char *launcher_db_cat_check(const char *name, int except);
/* Adds a category at the end. Its index, or -1 (bad name, or LDB_CAT_MAX). */
int launcher_db_cat_add(const char *name);
bool launcher_db_cat_rename(int cat, const char *name);
/* Removes a category; its apps become Unfiled. */
void launcher_db_cat_remove(int cat);

/* An app's category, or LDB_UNFILED. */
int launcher_db_app_cat(const char *app);
/* False if there is no room for another app. */
bool launcher_db_set_app_cat(const char *app, int cat);
/* When the app was first listed (UTC seconds), or 0 if not known. */
int64_t launcher_db_app_seen(const char *app);
/* Records `now` as the app's first-listed time if it has none (and now != 0). */
bool launcher_db_touch(const char *app, int64_t now);
/* Forgets an app (deleted). */
void launcher_db_forget(const char *app);

#endif
