/* pins.h — a device with a color TFT module (tests/port/test_color.c): Rev 0's wiring but for
 * the screen. TEST_PANEL 1: an ILI9341 as it comes; 2: an ILI9488 on its side, no RESET or
 * RST pins. */
#include "../../../firmware/devices/rev0/pins.h"

#undef LCD_NAME
#undef LCD_PANEL_W
#undef LCD_PANEL_H
#undef LCD_PITCH_UM
#undef LCD_ROT
#undef LCD_SCLK_HZ
#undef PIN_TOUCH_PENIRQ

#define LCD_SPI_INST     1
#define PIN_LCD_SCK      10
#define PIN_LCD_MOSI     11
#define PIN_LCD_CS       13
#define PIN_LCD_DC       8
#define LCD_PANEL_X      0
#define LCD_PANEL_Y      0
#define LCD_SCLK_HZ      10000000
#define LCD_INVERT       false
#define I2C_ADDR_FT6X36  0x38
#define PIN_TOUCH_PENIRQ 38
#if TEST_PANEL == 1
#define LCD_NAME         "ili9341"
#define LCD_CHIP         DBI_ILI9341
#define LCD_PANEL_W      240
#define LCD_PANEL_H      320
#define LCD_PITCH_UM     180
#define LCD_ROT          DBI_ROT_0
#define LCD_BGR          true
#define LCD_MIRROR       true
#define PIN_LCD_RST      7
#define PIN_TOUCH_RST    46
#define TOUCH_SWAP_XY    false
#define TOUCH_FLIP_X     false
#define TOUCH_FLIP_Y     false
#else
#define LCD_NAME         "ili9488"
#define LCD_CHIP         DBI_ILI9488
#define LCD_PANEL_W      320
#define LCD_PANEL_H      480
#define LCD_PITCH_UM     153
#define LCD_ROT          DBI_ROT_90
#define LCD_BGR          false
#define LCD_MIRROR       false
#define TOUCH_SWAP_XY    true
#define TOUCH_FLIP_X     false
#define TOUCH_FLIP_Y     true
#endif
