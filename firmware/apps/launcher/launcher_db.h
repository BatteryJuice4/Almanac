/*
 * launcher_db.h — the launcher's categories: FS_DATA_DIR/launcher.json on the card.
 *
 *   {
 *     "categories": ["Organizer", "Games", "Work"],
 *     "deleted": ["System"],
 *     "apps": {
 *       "tiles": {"category": "Games", "seen": "2026-11-24T15:30:00Z", "favorite": true},
 *       "memo": {"category": "Work"},
 *       "calc": {"category": ""}
 *     }
 *   }
 *
 * "categories" is the user's categories in their order. "apps" is keyed by app name (a
 * built-in app's os_app_t name, or an installed app's id): "category" is the user's
 * choice for it ("" = Unfiled; missing or an unknown name = no choice), "seen" is when
 * the device first listed an installed app (UTC; the launcher's newest/oldest order),
 * "favorite" true for those in the Favorites view.
 * Other keys are ignored and are not written back. "All" and "Unfiled" are not
 * categories (the launcher's own views).
 *
 * An app the user has not placed goes by its own list (os_app_t.categories, a package's
 * manifest): launcher_db_place() files it under the first of those the user has, or
 * makes the first one not in "deleted" (categories the user deleted or renamed, which
 * apps must not bring back; adding one again by hand takes it off).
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
/* The user adds a category at the end (no longer counted as deleted). Its index, or -1
 * (bad name, or LDB_CAT_MAX). */
int launcher_db_cat_add(const char *name);
bool launcher_db_cat_rename(int cat, const char *name);
/* Removes a category and remembers its name as deleted; its apps go back to their own
 * lists (launcher_db_place()). Renaming keeps the apps placed in it there. */
void launcher_db_cat_remove(int cat);

/* An app's category (after launcher_db_place()), or LDB_UNFILED. */
int launcher_db_app_cat(const char *app);
/* The user puts the app in `cat` (LDB_UNFILED too). False if there is no room. */
bool launcher_db_set_app_cat(const char *app, int cat);
/* True if the user chose the app's category. */
bool launcher_db_app_chosen(const char *app);
/* "App's own": the user's choice is forgotten (call launcher_db_place() next). */
void launcher_db_clear_app_cat(const char *app);
/* Files an app the user has not placed by its own '\n'-separated list of categories
 * (`cats`, best first; NULL = none), making a category if need be (see above). Returns
 * its category, or LDB_UNFILED. */
int launcher_db_place(const char *app, const char *cats);
/* True if the user deleted (or renamed) a category of this name. */
bool launcher_db_cat_deleted(const char *name);
/* When the app was first listed (UTC seconds), or 0 if not known. */
int64_t launcher_db_app_seen(const char *app);
/* Records `now` as the app's first-listed time if it has none (and now != 0). */
bool launcher_db_touch(const char *app, int64_t now);
/* In the Favorites view (the user's choice, in an app's hold menu). */
bool launcher_db_favorite(const char *app);
void launcher_db_set_favorite(const char *app, bool on);
/* Forgets an app (deleted). */
void launcher_db_forget(const char *app);

#endif
