/*
 * help.h — the built-in apps' Help: a page each, opened from the last menu of any of the
 * app's screens (the OS adds the item, ui_set_help_hooks). The pages are written in
 * assets/help/<language>.md; tools/helpconv.py makes assets/gen/help.c of them. A new
 * built-in app gets a page there.
 */
#ifndef PDA_APPS_HELP_H
#define PDA_APPS_HELP_H

typedef struct {
    const char *lang, *app; /* "en", os_app_t.name */
    const char *text;       /* light Markdown (ui/rich.h) */
} help_page_t;

extern const help_page_t help_pages[]; /* English first */
extern const int help_page_count;

/* The app's page in the user's first language that has one, else in English; NULL: none. */
const char *help_text(const char *app);
/* Puts the Help item in the menus of the app on screen. */
void help_setup(void);

#endif
