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

#endif
