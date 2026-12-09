/*
 * beam_app.h — beaming a card app (2026-12-09, docs/beam.md "kind: app"): the package's
 * files packed into a beam's body, and installing one that arrived. Never its data
 * (PDA/appdata/<id>/), which stays on the sender; on the receiver an app replaced keeps
 * its own.
 *
 * Body: for each file, a line "file: <path> <length>", its bytes, then "\n". Paths are
 * relative to the package folder, '/' between folders (at most 4 deep), each part made of
 * printable characters, not starting with '.'; at most BEAM_APP_FILES files.
 */
#ifndef PDA_OS_BEAM_APP_H
#define PDA_OS_BEAM_APP_H

#include <stdbool.h>

#include "os/beam.h"

#define BEAM_APP_FILES 128
#define BEAM_APP_DEPTH 4

/* Packs the package folder `dir` into out. Returns the length, or -1 if it does not fit
 * or cannot be read. */
int beam_app_pack(const char *dir, char *out, int cap);
/* Checks a body's layout and paths, and that it has a manifest.json. */
bool beam_app_check(const char *body, int len);
/* Writes the body's files into `dir` (made; it should not exist). False on an error. */
bool beam_app_unpack(const char *body, int len, const char *dir);
/* The receiver's question: install, or replace (with both versions). */
void beam_app_question(const beam_info_t *in, const char *from, char *out, int cap);
/* The beam_store_fn for BEAM_APP: installs it (replacing an installed copy). */
bool beam_app_store(const char *body, int len);

#endif
