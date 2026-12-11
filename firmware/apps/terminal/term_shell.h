/*
 * term_shell.h — the Terminal's local command line (docs/terminal.md): commands for the
 * card's files and the device's state. It reads the bytes the terminal's keys send
 * (vt_key: CR, DEL, ESC [ A ...) and writes text for the emulator.
 *
 * Paths are on the card only: "/" is the card's root (/sd); the internal flash, with the
 * Wi-Fi and mail passwords, is not reachable.
 */
#ifndef PDA_TERM_SHELL_H
#define PDA_TERM_SHELL_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    void (*out)(const char *s, int n); /* text for the screen ("\r\n" line ends) */
    void (*clear)(void);               /* the "clear" command */
} tsh_io_t;

/* Starts a session: a greeting and the prompt. cols: the screen's width now. */
void tsh_start(const tsh_io_t *io, int cols);
/* The screen's width changed (ls's columns, the editing line). */
void tsh_set_cols(int cols);
/* Bytes from the keys. */
void tsh_input(const char *s, int n);
/* The Terminal closed (its heap, with the session, is gone). */
void tsh_forget(void);
/* A session is open (tsh_start ran and no tsh_forget since). */
bool tsh_active(void);
/* Where the session's memory comes from (NULL: the app heap, os_app_alloc, the default).
 * The simulator's host shell (simlib_shell) gives its own, so a session outlives apps. */
void tsh_set_alloc(void *(*alloc)(size_t size));

#endif
