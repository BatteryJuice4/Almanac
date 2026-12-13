/*
 * backup.h — copies of the user's small files on the card itself (docs/decisions.md
 * 2026-12-13): PDA/backup/2026-12-13.zip, one a night, the last seven kept. They guard
 * against mistakes and bad syncs, not against a lost or broken card (Almanac Desktop's
 * backups do that).
 *
 * A backup is an ordinary ZIP file (stored, not compressed) with the files as they are on
 * the card: contacts.vcf, datebook.ics, todo.json, expenses.csv, launcher.json, the memos (memos/),
 * and settings.json (this device's settings without passwords, pairings and Wi-Fi: cfg_export).
 * A night on which nothing but the settings changed makes none, so the seven are seven
 * different states. Restoring puts chosen parts back and first saves what is there now.
 *
 * Made at 3 at night by a background wake (os/bgwake.c; no Wi-Fi), or when the device next
 * turns off if it could not wake then. Setting "backup.on", on by default.
 */
#ifndef PDA_OS_BACKUP_H
#define PDA_OS_BACKUP_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"

#define BACKUP_DIR  "/sd/PDA/backup"
#define BACKUP_KEEP 7
#define BACKUP_HOUR 3 /* local time */

enum { /* parts of a backup, for restoring */
    BACKUP_CONTACTS = 1 << 0,
    BACKUP_EVENTS = 1 << 1,
    BACKUP_TODOS = 1 << 2,
    BACKUP_MEMOS = 1 << 3, /* memos made since then stay */
    BACKUP_EXPENSES = 1 << 4,
    BACKUP_SETTINGS = 1 << 5, /* and the launcher's categories */
};

typedef struct {
    char name[24]; /* 2026-12-13.zip, 2026-12-13-2.zip */
    int16_t year;
    int8_t month, day;
    int8_t nth;    /* 1, 2... of that day */
    uint32_t size;
} backup_item_t;

bool backup_enabled(void);
void backup_set_enabled(bool on);
/* The first BACKUP_HOUR after `last` (both UTC). */
int64_t backup_due_after(int64_t last);

/* Makes one now. 0 = made, 1 = nothing changed since the newest one, or a HAL_FS_E* error.
 * Deletes the oldest beyond BACKUP_KEEP, never `spare` (a name, or NULL). Uses about 20 KB
 * of the app heap while it runs. */
int backup_make(const char *spare);

int backup_list(backup_item_t *out, int cap); /* newest first */
/* What is in it: BACKUP_* bits, and how many memos. 0 or an error. */
int backup_look(const char *name, unsigned *parts, int *memos);
/* Puts parts back, after saving what is there now. 0 or an error: then what was being put
 * back when it failed is as it was. */
int backup_restore(const char *name, unsigned parts);

#endif
