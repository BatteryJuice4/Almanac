/*
 * term_lang.h — the scripting language of the Terminal's local shell (docs/terminal.md
 * "Scripts"): fish-like, our own code following fish's behaviour (fish is GPL-2.0, none
 * of its code is used).
 *
 *   set NAME VALUE...      variables are lists; $NAME, $NAME[2], $NAME[-1], $NAME[2..3]
 *   if / else if / else / end, while / end, for NAME in WORDS / end, begin / end
 *   function NAME / end    its arguments in $argv; set -l is local to it
 *   (command)              its output, a line an element
 *   and, or, not, &&, ||   on $status
 *   a | b                  pipes between the shell's own commands
 *   > FILE, >> FILE        output into a file on the card
 *   NAME.fish, /PDA/scripts/NAME.fish   scripts on the card, run by name
 *
 * It runs inside term_shell.c: the shell's commands (ls, cat, ...) come through the
 * host's `command`, its output through tl_out. Everything lives on the app heap.
 */
#ifndef PDA_TERM_LANG_H
#define PDA_TERM_LANG_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    void (*screen)(const char *s, int n); /* text for the screen, "\n" line ends */
    /* the shell's own commands: their status, or -1 if `argv[0]` is not one */
    int (*command)(int argc, char **argv);
    /* a user's path as a card path ("/sd/..."): false if too long */
    bool (*resolve)(const char *p, char *full, int cap);
    const char *(*cwd)(void); /* as the user sees it */
} tl_host_t;

/* Sets the interpreter up (once per session): false without memory. */
bool tl_init(const tl_host_t *host);
/* The Terminal closed: its heap is gone. */
void tl_forget(void);
/* Where the language's memory comes from (NULL: os_app_alloc); set by tsh_set_alloc. */
void tl_set_alloc(void *(*alloc)(size_t size));

/* Runs what was typed (or a script's text): its status. Errors go to the screen. */
int tl_run(const char *src);
/* True if `src` is unfinished: an open block, quote, bracket, or a trailing | && || \. */
bool tl_incomplete(const char *src);
/* After tl_run: true if `exit` was typed at the top level (the shell starts again). */
bool tl_exit_asked(void);

/* Output of a command: into the pipe or (command) being collected, else the screen. */
void tl_out(const char *s, int n);
/* An error message: always to the screen; the command's status becomes 1. */
void tl_err(const char *s);
/* True when output goes to the screen (not into a pipe, a (command) or a file). */
bool tl_to_screen(void);

/* For colouring and completion: a language word (if, set, ...), a function, a script. */
bool tl_known(const char *name, int n);
/* The i-th name (from 0) of the language's words, functions and scripts; NULL after. */
const char *tl_name(int i);

#endif
