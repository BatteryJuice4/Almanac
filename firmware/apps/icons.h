/*
 * icons.h — 32x32 launcher icons for the built-in apps, original line art drawn with
 * framebuffer primitives. Mono theme: black on white. Color theme: a few accent colors.
 * `selected` draws the pressed (inverted) look.
 */
#ifndef PDA_APPS_ICONS_H
#define PDA_APPS_ICONS_H

#include <stdbool.h>

#define ICON_SIZE 32

void icon_datebook(int x, int y, bool selected);
void icon_address(int x, int y, bool selected);
void icon_todo(int x, int y, bool selected);
void icon_memo(int x, int y, bool selected);
void icon_calc(int x, int y, bool selected);
void icon_clock(int x, int y, bool selected);
void icon_ir(int x, int y, bool selected);
void icon_nfc(int x, int y, bool selected);
void icon_mesh(int x, int y, bool selected);
void icon_mail(int x, int y, bool selected);
void icon_messages(int x, int y, bool selected);
void icon_calls(int x, int y, bool selected);
void icon_flashlight(int x, int y, bool selected);
void icon_macros(int x, int y, bool selected);
void icon_trash(int x, int y, bool selected);
void icon_weather(int x, int y, bool selected);
void icon_terminal(int x, int y, bool selected);
void icon_phone(int x, int y, bool selected);
void icon_settings(int x, int y, bool selected);
void icon_security(int x, int y, bool selected);
void icon_sketch(int x, int y, bool selected);
void icon_worldclock(int x, int y, bool selected);
void icon_expense(int x, int y, bool selected);
void icon_air(int x, int y, bool selected);
void icon_camera(int x, int y, bool selected);
void icon_gps(int x, int y, bool selected);
void icon_voice(int x, int y, bool selected);
void icon_thermal(int x, int y, bool selected);
void icon_radio(int x, int y, bool selected);
void icon_photos(int x, int y, bool selected);
void icon_files(int x, int y, bool selected);
void icon_transfer(int x, int y, bool selected);
void icon_store(int x, int y, bool selected);
void icon_reader(int x, int y, bool selected);
void icon_gallery(int x, int y, bool selected);
void icon_generic(int x, int y, bool selected);

#endif
