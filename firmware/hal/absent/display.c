/* display.c — hal_lcd_* with no display (docs/porting.md): the device was built without it. */
#include "hal.h"

/* The OS still lays itself out for a screen (and runs, over the console). */
static const hal_lcd_info_t s_info = {"none", 240, 320, 284, false};

const hal_lcd_info_t *hal_lcd_info(void)
{
    return &s_info;
}
bool hal_lcd_init(void)
{
    return false;
}
bool hal_lcd_present(void)
{
    return false;
}
void hal_lcd_set_mode(hal_lcd_mode_t mode)
{
    (void)mode;
}
void hal_lcd_flush(const uint8_t *fb, int y0, int y1)
{
    (void)fb;
    (void)y0;
    (void)y1;
}
void hal_power_doze(bool on)
{
    (void)on;
}
