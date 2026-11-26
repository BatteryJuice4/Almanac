/*
 * mip_lcd.c — Sharp memory-in-pixel LCD frames (see mip_lcd.h).
 *
 * UNTESTED ON HARDWARE.
 */
#include "mip_lcd.h"

#include <string.h>

int mip_lcd_screen_w(const mip_lcd_t *m)
{
    return m->rot == MIP_ROT_0 ? m->panel_w : m->panel_h;
}

int mip_lcd_screen_h(const mip_lcd_t *m)
{
    return m->rot == MIP_ROT_0 ? m->panel_h : m->panel_w;
}

static int line_bytes(const mip_lcd_t *m)
{
    return m->panel_w / 8;
}

bool mip_lcd_init(mip_lcd_t *m)
{
    if (!m->bus || !m->shadow || m->panel_w <= 0 || m->panel_w > MIP_LINE_MAX_PX ||
        m->panel_w % 8 || m->panel_h <= 0 || m->panel_h > MIP_LINES_MAX || m->rot > MIP_ROT_270) {
        return false;
    }
    memset(m->shadow, m->white_one ? 0xFF : 0x00, (size_t)m->panel_h * (size_t)line_bytes(m));
    return true;
}

void mip_lcd_clear(mip_lcd_t *m)
{
    /* M2 = H, M0 = L: mode (3 clocks) + dummy; "more than 13ck" of transfer period follow,
     * so two bytes (16 clocks) in all. */
    static const uint8_t cmd[2] = {MIP_M2_CLEAR, 0x00};
    m->bus->select(m->bus->ctx, true);
    m->bus->send(m->bus->ctx, cmd, sizeof(cmd));
    m->bus->wait(m->bus->ctx);
    m->bus->select(m->bus->ctx, false);
    memset(m->shadow, m->white_one ? 0xFF : 0x00, (size_t)m->panel_h * (size_t)line_bytes(m));
}

/* Is screen pixel (x, y) white? */
static bool fb_white(const uint8_t *fb, int w, int x, int y)
{
    uint32_t i = (uint32_t)y * (uint32_t)w + (uint32_t)x;
    uint8_t b = fb[i / 2];
    uint8_t c = (i & 1) ? (uint8_t)(b >> 4) : (uint8_t)(b & 0x0F);
    return (c & 7u) == 7u; /* UI_WHITE; every other color is black in mono */
}

/* Screen position of panel pixel `p` on gate line `l` (both from 0). */
static void to_screen(const mip_lcd_t *m, int p, int l, int *x, int *y)
{
    switch (m->rot) {
    case MIP_ROT_90:
        *x = m->panel_h - 1 - l;
        *y = p;
        break;
    case MIP_ROT_270:
        *x = l;
        *y = m->panel_w - 1 - p;
        break;
    default:
        *x = p;
        *y = l;
        break;
    }
}

int mip_lcd_update(mip_lcd_t *m, const uint8_t *fb, int y0, int y1, bool all)
{
    const int sw = mip_lcd_screen_w(m), sh = mip_lcd_screen_h(m);
    const int bpl = line_bytes(m);
    if (all) {
        y0 = 0;
        y1 = sh - 1;
    }
    if (y0 < 0) {
        y0 = 0;
    }
    if (y1 > sh - 1) {
        y1 = sh - 1;
    }
    if (y0 > y1) {
        return 0;
    }

    /* Which gate lines and which pixels along them the rows touch. */
    int l0 = 0, l1 = m->panel_h - 1, p0 = 0, p1 = m->panel_w - 1;
    if (m->rot == MIP_ROT_0) {
        l0 = y0;
        l1 = y1;
    } else if (m->rot == MIP_ROT_90) {
        p0 = y0;
        p1 = y1;
    } else {
        p0 = m->panel_w - 1 - y1;
        p1 = m->panel_w - 1 - y0;
    }

    int sent = 0, k = 0;
    for (int l = l0; l <= l1; l++) {
        uint8_t *shl = m->shadow + (size_t)l * (size_t)bpl;
        uint8_t *pkt = m->buf[k];
        uint8_t *line = pkt + 1;
        memcpy(line, shl, (size_t)bpl);
        for (int p = p0; p <= p1; p++) {
            int x, y;
            to_screen(m, p, l, &x, &y);
            bool one = fb_white(fb, sw, x, y) == m->white_one;
            uint8_t bit = (uint8_t)(1u << (p & 7)); /* D1 is sent first: LSB first */
            if (one) {
                line[p >> 3] |= bit;
            } else {
                line[p >> 3] &= (uint8_t)~bit;
            }
        }
        if (!all && !memcmp(line, shl, (size_t)bpl)) {
            continue;
        }
        memcpy(shl, line, (size_t)bpl);
        if (sent == 0) {
            static const uint8_t mode = MIP_M0_UPDATE;
            m->bus->select(m->bus->ctx, true);
            m->bus->send(m->bus->ctx, &mode, 1);
        }
        pkt[0] = (uint8_t)(l + 1); /* gate line address, from 1 */
        pkt[1 + bpl] = 0x00;       /* 8 dummy clocks */
        m->bus->send(m->bus->ctx, pkt, (size_t)bpl + 2);
        k ^= 1; /* the other buffer is free: its send started before this one */
        sent++;
    }
    if (sent) {
        static const uint8_t trailer = 0x00; /* the last line's 8 more dummy clocks */
        m->bus->send(m->bus->ctx, &trailer, 1);
        m->bus->wait(m->bus->ctx);
        m->bus->select(m->bus->ctx, false);
    }
    return sent;
}
