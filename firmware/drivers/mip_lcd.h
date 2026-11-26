/*
 * mip_lcd.h — Sharp memory-in-pixel LCDs (the LS044Q7DH01 on this device).
 *
 * From Sharp's spec LCP2111038A (LS044Q7DH01), §6-5 and §6-6: a frame is SCS high, the
 * mode bits M0 M1 M2 and 5 dummy bits, then for each gate line its 8-bit address, the
 * line's pixels (D1 first) and 8 dummy bits, and 8 more dummy bits after the last line
 * ("16ck" data transfer period); several lines may follow one another in one frame.
 * Everything is sent least significant bit first: the address of line 1 is AG0 = H, line
 * 240 is AG4..AG7 = H (Table in §6-6). All Clear (M2) writes white. With EXTMODE = H the
 * COM inversion comes from EXTCOMIN and M1 is ignored, so it is sent as 0.
 *
 * Not stated in LCP2111038A, so assumed from Sharp's other memory LCDs: a pixel bit of 1
 * is white (MIP_WHITE_ONE). Flip `white_one` if the image comes out inverted.
 *
 * The panel's gate lines run along its long side, so in this device's portrait
 * orientation every screen row crosses every panel line. The driver therefore keeps a
 * 1-bit copy of what the panel shows (`shadow`) and sends only the lines whose pixels
 * changed in the rows it is given: typing a letter sends a few lines, not all 240.
 *
 * Plain C over a small bus (mip_bus_t); no allocation. board/lcd_pico.c is the RP2350 bus
 * (PIO + DMA); tests/unit/test_mip_lcd.c checks the format against a fake bus.
 *
 * UNTESTED ON HARDWARE.
 */
#ifndef PDA_DRV_MIP_LCD_H
#define PDA_DRV_MIP_LCD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MIP_LINE_MAX_PX 400 /* longest gate line supported (pixels) */
#define MIP_LINES_MAX   255 /* 8-bit gate line addresses */

/* Mode byte (sent LSB first: bit 0 = M0). */
#define MIP_M0_UPDATE 0x01u /* data update */
#define MIP_M1_VCOM   0x02u /* frame inversion (EXTMODE = L only) */
#define MIP_M2_CLEAR  0x04u /* all clear */

typedef struct {
    void *ctx;
    /* SCS: true = high (selected), including the setup time after rising (tsSCS 3 us) and
     * the hold time before falling (thSCS 1 us, after the last bit is out). */
    void (*select)(void *ctx, bool on);
    /* Send n bytes, each LSB first. May return before they are out, but first waits for
     * the previous send to finish: a buffer may be reused once the next send returned. */
    void (*send)(void *ctx, const uint8_t *data, size_t n);
    /* Wait until everything sent is out. */
    void (*wait)(void *ctx);
} mip_bus_t;

/* How the portrait screen sits on the panel. */
typedef enum {
    MIP_ROT_0 = 0, /* the panel is portrait already: screen row = gate line */
    MIP_ROT_90,    /* screen = panel turned 90 degrees clockwise (panel line 1 on the right) */
    MIP_ROT_270,   /* screen = panel turned 90 degrees anticlockwise (line 1 on the left) */
} mip_rot_t;

typedef struct {
    const mip_bus_t *bus;
    int16_t panel_w; /* pixels per gate line (native width): 320 */
    int16_t panel_h; /* gate lines (native height): 240 */
    uint8_t rot;     /* mip_rot_t */
    bool white_one;  /* a pixel bit of 1 is white */
    uint8_t *shadow; /* panel_h * panel_w / 8 bytes: what the panel shows */
    uint8_t buf[2][MIP_LINE_MAX_PX / 8 + 2]; /* line packets being sent */
} mip_lcd_t;

/* Screen size in the device's orientation. */
int mip_lcd_screen_w(const mip_lcd_t *m);
int mip_lcd_screen_h(const mip_lcd_t *m);

/* Check the settings and mark the shadow white (the state after mip_lcd_clear). False if
 * the panel size is not supported. */
bool mip_lcd_init(mip_lcd_t *m);

/* All Clear: the panel's memory becomes white, and so does the shadow. */
void mip_lcd_clear(mip_lcd_t *m);

/*
 * Bring the panel up to date with screen rows [y0, y1] of a 4-bit-per-pixel framebuffer
 * (hal.h's format: pixel x of row y in byte (y * w + x) / 2, even x in the low nibble, w
 * the screen width). A pixel is white when its color is white (index 7; ui/color.h), else
 * black, as in mono mode. `all` resends every line whatever changed (Sharp recommends
 * frequent updates against static, LCP2111038A p.4). Returns the number of lines sent.
 */
int mip_lcd_update(mip_lcd_t *m, const uint8_t *fb, int y0, int y1, bool all);

#endif /* PDA_DRV_MIP_LCD_H */
