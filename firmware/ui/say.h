/*
 * say.h — what the screen reader says (Settings ▸ Comfort ▸ Screen Reader, os/screenrd.c).
 * The toolkit tells it what was selected or tapped: a control reached with the keys or
 * tapped, a list row, a menu item, a form's title as it opens, a dialog's text. Nothing
 * happens while it is off. What is said waits until the event is handled, so the newest wins.
 */
#ifndef PDA_UI_SAY_H
#define PDA_UI_SAY_H

#include <stdbool.h>

#include "ui/form.h"

/* Set by os/screenrd.c while the screen reader is on (NULL: off). add: after what waits. */
extern void (*ui_say_hook)(const char *text, bool add);

static inline bool ui_say_on(void)
{
    return ui_say_hook != NULL;
}
/* Says text in place of what waits to be said / after it. */
void ui_say(const char *text);
void ui_say_more(const char *text);
/* Says what a control is and holds ("Save, button", "Alarm, check box, ticked"). */
void ui_say_widget(ui_form_t *f, const ui_widget_t *w);
/* A form opening: its title. */
void ui_say_form(ui_form_t *f);
/* An event about to be handled: a control tapped says what it is now. */
void ui_say_event(const evt_t *e);
/* Before the loops wait: another form in front says its title, the keys moved say where. */
void ui_say_check(void);
/* The app changed: the next form says its title even if it is the same one. */
void ui_say_forget(void);
/* The screen reader turned on: what shows now is taken as heard. */
void ui_say_settle(void);

#endif
