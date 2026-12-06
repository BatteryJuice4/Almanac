/*
 * voice_link.h — links from memos to voice memos (docs/audio.md "Memos"). A link is one
 * Markdown line in the memo's .md file, the recording's path taken from the memos folder:
 *
 *   [Voice memo: 2026-12-06_15-30-12 (0:42)](../voice/2026-12-06_15-30-12.wav)
 *
 * Spaces, parentheses and % in a file name are written as %20, %28, %29 and %25.
 * Pure code (tests/unit/test_audio.c).
 */
#ifndef PDA_APP_VOICE_LINK_H
#define PDA_APP_VOICE_LINK_H

#include <stdbool.h>
#include <stdint.h>

#define VOICE_LINK_DIR   "../voice/"
#define VOICE_LINK_LABEL "Voice memo: "

/* The link line for a recording (its file name, its length). Returns its length, or -1. */
int voice_link_make(const char *file, uint32_t ms, char *out, int cap);
/* The file name of the first link in text. False if there is none. */
bool voice_link_find(const char *text, char *file, int cap);
/* Points the links to old_file at new_file (and the label's name with them), in place in
 * text (cap bytes). Returns the number changed, or -1 if the text would not fit. */
int voice_link_rename(char *text, int cap, const char *old_file, const char *new_file);

#endif
