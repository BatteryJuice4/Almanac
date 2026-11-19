/*
 * color.h — the 8 physical colors of the JDI LPM027M128C panel.
 *
 * A color index is the panel's 3-bit RGB value (R = bit 2, G = bit 1, B = bit 0), so the
 * display driver can pack it straight into the transfer format. The framebuffer stores
 * one index per 4-bit nibble; bit 3 is reserved and must be 0.
 *
 * UI code should not use these directly. It draws with theme roles (Phase 3), which map
 * to these colors. In mono mode every color except white is shown as black, so text and
 * lines in any color stay visible on a white form.
 */
#ifndef PDA_UI_COLOR_H
#define PDA_UI_COLOR_H

#include <stdbool.h>
#include <stdint.h>

typedef uint8_t ui_color_t;

#define UI_BLACK   ((ui_color_t)0)
#define UI_BLUE    ((ui_color_t)1)
#define UI_GREEN   ((ui_color_t)2)
#define UI_CYAN    ((ui_color_t)3)
#define UI_RED     ((ui_color_t)4)
#define UI_MAGENTA ((ui_color_t)5)
#define UI_YELLOW  ((ui_color_t)6)
#define UI_WHITE   ((ui_color_t)7)

#define UI_COLOR_COUNT 8

/* Color actually shown by the panel for `c` in the given mode. */
static inline ui_color_t ui_color_resolve(ui_color_t c, bool color_mode)
{
    c &= 7u;
    if (color_mode) {
        return c;
    }
    return c == UI_WHITE ? UI_WHITE : UI_BLACK;
}

/* 24-bit 0xRRGGBB value used by the simulator and screenshots. */
static inline uint32_t ui_color_rgb(ui_color_t c)
{
    return ((c & 4u) ? 0xFF0000u : 0) | ((c & 2u) ? 0x00FF00u : 0) | ((c & 1u) ? 0x0000FFu : 0);
}

#endif /* PDA_UI_COLOR_H */
