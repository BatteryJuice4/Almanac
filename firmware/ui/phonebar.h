/*
 * phonebar.h — a phone's status line at the top of the screen and its soft keys' line at the
 * bottom (docs/phone.md): what the writing area is to a device with a pen.
 *
 * Status line: the modem's signal, Wi-Fi, the title row's icons (os/statusbar.h), then how letters
 * are typed, the battery and the time. Soft keys: what the left key, OK and the right key do now
 * (ui_form_soft_names(), or ui_soft() while a dialog that is not a form is open).
 */
#ifndef PDA_UI_PHONEBAR_H
#define PDA_UI_PHONEBAR_H

#include <stdbool.h>
#include <stdint.h>

void ui_phonebar_draw(void);
/* Draws what changed; ui_fb_flush() calls it. */
void ui_phonebar_refresh(void);
/* Until the time shown changes. */
int32_t ui_phonebar_wait_ms(void);
/* Brings the title row's icons up to date (the launcher's): news: something arrived. */
void ui_phonebar_set_icons(void (*fn)(bool news));
/* The app in front names its keys itself (the launcher), "" for none; NULL: as usual. */
void ui_phonebar_set_names(const char *left, const char *mid, const char *right);

#endif
