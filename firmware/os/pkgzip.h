/*
 * pkgzip.h — one-file app packages (docs/store.md): a `.pda` file is a ZIP of a package
 * folder's files (manifest.json, main.lua or app.bin, icon.pbm, lang/..., the app's own
 * files) at the archive's root, or all inside one top folder named `<something>.pda/`.
 *
 * Rules: names of printable characters, no part starting with '.', no '\' or ':', at most
 * PKGZIP_DEPTH folders deep; at most PKGZIP_FILES files and PKGZIP_MAX_BYTES unpacked;
 * stored or DEFLATE entries only; manifest.json at the root.
 *
 * Installing unpacks into PDA/apps/.incoming, reads the manifest with the device's own
 * rules (pkg_read_manifest) and swaps the folder in (pkg_swap_in): a failure leaves the
 * installed version as it was. The app's data (PDA/appdata/<id>/) is never touched.
 *
 * A `.pda` file copied into PDA/apps/ by hand is installed at the next scan: its id is the
 * file name up to the first '.' (ids have no dots), so `tally.pda` and `tally.1.2.pda`
 * both install Tally. The file is removed once installed; one that fails is renamed to
 * `<name>.failed` so it is not tried again.
 */
#ifndef PDA_OS_PKGZIP_H
#define PDA_OS_PKGZIP_H

#include <stdbool.h>
#include <stddef.h>

#define PKGZIP_MAX_BYTES (4u * 1024u * 1024u)
#define PKGZIP_FILES     256
#define PKGZIP_DEPTH     4
/* Working memory for pkgzip_check / pkgzip_install: the archive's directory and the
 * decompressor (keep it off the stack: the app heap, os_app_alloc). */
#define PKGZIP_WORK_SIZE (112u * 1024u)

enum {
    PKGZIP_OK = 0,
    PKGZIP_EOPEN = -1,     /* cannot read the file */
    PKGZIP_EFORMAT = -2,   /* not a ZIP, damaged, or an entry we cannot unpack */
    PKGZIP_ENAME = -3,     /* a file name breaks the rules */
    PKGZIP_EBIG = -4,      /* too many files or too big unpacked */
    PKGZIP_EMANIFEST = -5, /* no manifest.json, or one this device refuses */
    PKGZIP_EWRITE = -6,    /* the card refused a write */
    PKGZIP_EID = -7,       /* not a valid app id */
    PKGZIP_EMEMORY = -8,   /* no working memory */
};

/* Checks the archive's rules without unpacking it. Unpacked size and file count in
 * *bytes and *files if not NULL. */
int pkgzip_check(const char *path, void *work, size_t size, unsigned *bytes, unsigned *files);

/* Installs the package in `path` as app `id` (replacing an installed copy). */
int pkgzip_install(const char *path, const char *id, void *work, size_t size);

/* The id of a hand-copied package file name (`tally.pda`, `tally.1.2.pda`); false if the
 * name is not one. */
bool pkgzip_id_of(const char *file_name, char *id, int cap);

/* Installs every `.pda` file in PDA/apps/ (pkg_scan calls it first). Returns how many were
 * installed. Takes its working memory from the app heap and gives it back. */
int pkgzip_install_dropped(void);

/* A short message for an error code. */
const char *pkgzip_error(int rc);

#endif
