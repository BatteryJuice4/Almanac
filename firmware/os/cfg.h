/*
 * cfg.h — system settings, kept in RAM and saved to FS_SETTINGS (a flat JSON object).
 *
 * Keys are short dotted names ("display.color", "clock.alarm"). Values are integers,
 * booleans, or short strings. Setters mark the store dirty; the OS saves it when an app
 * stops (and before sleep, from Phase 2), so a burst of changes is one flash write.
 * Code that must not lose a change calls cfg_save() itself.
 *
 * Unknown keys found in the file are kept and written back unchanged.
 */
#ifndef PDA_OS_CFG_H
#define PDA_OS_CFG_H

#include <stdbool.h>
#include <stdint.h>

#define CFG_KEY_MAX  24 /* including the NUL */
#define CFG_STR_MAX  40
#define CFG_MAX_KEYS 80

/* Loads the file (a missing or corrupt file leaves the defaults). */
void cfg_load(void);
/* There was no settings file, and none has been saved since: a new (or reset) device. */
bool cfg_fresh(void);
/* Writes the file if anything changed. Returns 0 or a HAL_FS_E* code. */
int cfg_save(void);
bool cfg_dirty(void);
/* Forgets every setting (tests, "reset to defaults"). Does not touch the file. */
void cfg_clear(void);

int32_t cfg_get_int(const char *key, int32_t def);
bool cfg_get_bool(const char *key, bool def);
const char *cfg_get_str(const char *key, const char *def);

/* Return false if the store is full or the key/value is too long. */
bool cfg_set_int(const char *key, int32_t v);
bool cfg_set_bool(const char *key, bool v);
bool cfg_set_str(const char *key, const char *v);

/* Forgets every setting whose key starts with `prefix`, so it reads as its default again. */
void cfg_forget(const char *prefix);

/* Backups (os/backup.c): the settings whose key `keep` likes, written as the file is, and put
 * back from such text (others stay as they are; cfg_save() afterwards). */
struct fs_writer;
void cfg_export(struct fs_writer *w, bool (*keep)(const char *key));
void cfg_import(const char *text, int len, bool (*keep)(const char *key));

#endif /* PDA_OS_CFG_H */
