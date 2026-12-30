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

/* Touch to hear (Settings ▸ Comfort ▸ Screen reader): a tap in the app area says what is
 * there and does nothing else; a second tap on the same place soon after acts as a tap. */
extern bool ui_say_touch;
/* The loops, as an event arrives: true if it was a pen event held back (not to be handled). */
bool ui_say_pen(const evt_t *e);
/* A dialog drawn by itself (a menu, a pop-up list, an alert) says what is at x, y while open. */
void ui_say_push_at(bool (*fn)(int x, int y));
void ui_say_pop_at(void);
/* The card app's own drawing: asked what is at x, y (pda_say_describe; false: not asked). */
extern bool (*ui_say_app_at)(int x, int y);

#endif
