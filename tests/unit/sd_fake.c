#include "sd_fake.h"

#include <stdlib.h>
#include <string.h>

static void put(sd_fake_t *f, uint8_t b)
{
    f->out[f->out_tail] = b;
    f->out_tail = (f->out_tail + 1) % (int)sizeof(f->out);
}

static bool out_empty(const sd_fake_t *f)
{
    return f->out_head == f->out_tail;
}

static void put_block(sd_fake_t *f, const uint8_t *p, int n)
{
    put(f, 0xFF); /* access time */
    put(f, 0xFE);
    for (int i = 0; i < n; i++) {
        put(f, p[i]);
    }
    uint16_t crc = sd_crc16(p, (size_t)n);
    if (f->corrupt_reads > 0) {
        f->corrupt_reads--;
        crc ^= 0x1234;
    }
    put(f, (uint8_t)(crc >> 8));
    put(f, (uint8_t)crc);
}

static bool sdhc(const sd_fake_t *f)
{
    return f->kind == FAKE_SDHC;
}

/* Address argument to sector; false if misaligned or out of range. */
static bool lba_of(const sd_fake_t *f, uint32_t arg, uint32_t *lba)
{
    if (!sdhc(f)) {
        if (arg % 512) {
            return false;
        }
        arg /= 512;
    }
    *lba = arg;
    return arg < f->sectors;
}

static void csd(const sd_fake_t *f, uint8_t *c)
{
    memset(c, 0, 16);
    if (sdhc(f)) {
        uint32_t c_size = f->sectors / 1024 - 1;
        c[0] = 0x40;
        c[5] = 0x59; /* READ_BL_LEN 9 */
        c[7] = (uint8_t)((c_size >> 16) & 0x3F);
        c[8] = (uint8_t)(c_size >> 8);
        c[9] = (uint8_t)c_size;
    } else {
        /* sectors = (c_size + 1) << (mult + 2): READ_BL_LEN 9, mult 7 => *512 */
        uint32_t c_size = f->sectors / 512 - 1, mult = 7;
        c[0] = 0x00;
        c[5] = 0x59;
        c[6] = (uint8_t)((c_size >> 10) & 3);
        c[7] = (uint8_t)(c_size >> 2);
        c[8] = (uint8_t)((c_size & 3) << 6);
        c[9] = (uint8_t)((mult >> 1) & 3);
        c[10] = (uint8_t)((mult & 1) << 7);
    }
    c[15] = (uint8_t)((sd_crc7(c, 15) << 1) | 1);
}

static void command(sd_fake_t *f)
{
    f->cmds++;
    uint8_t idx = f->cmd[0] & 0x3F;
    uint32_t arg = ((uint32_t)f->cmd[1] << 24) | ((uint32_t)f->cmd[2] << 16) |
                   ((uint32_t)f->cmd[3] << 8) | f->cmd[4];
    bool app = f->app;
    f->app = false;
    uint8_t idle = f->idle ? 0x01 : 0x00;
    if (idx == 12) {
        bool was = f->st == ST_READ_MULTI;
        f->st = ST_CMD;
        f->out_head = f->out_tail = 0;
        put(f, 0x3C); /* stuff byte that looks like a response */
        put(f, 0x00);
        if (was) {
            f->busy_until = f->now_us + 20;
        }
        return;
    }
    if ((f->crc_on || idx == 0 || idx == 8) &&
        ((sd_crc7(f->cmd, 5) << 1) | 1) != f->cmd[5]) {
        put(f, 0xFF);
        put(f, (uint8_t)(0x08 | idle));
        return;
    }
    put(f, 0xFF); /* NCR: one byte before the response */
    if (idx == 0) {
        f->idle = true;
        f->crc_on = false;
        f->st = ST_CMD;
        put(f, 0x01);
        return;
    }
    if (app && idx == 41) {
        if (f->kind == FAKE_MMC) {
            put(f, (uint8_t)(0x04 | idle));
            return;
        }
        if (f->init_polls > 0) {
            f->init_polls--;
            put(f, 0x01);
        } else {
            f->idle = false;
            put(f, 0x00);
        }
        return;
    }
    switch (idx) {
    case 8:
        if (f->kind == FAKE_SDSC_V1 || f->kind == FAKE_MMC) {
            put(f, 0x05);
        } else {
            put(f, idle);
            put(f, 0);
            put(f, 0);
            put(f, f->kind == FAKE_LOW_VOLTAGE ? 0x02 : (uint8_t)(f->cmd[3] & 0x0F));
            put(f, f->cmd[4]);
        }
        return;
    case 55:
        f->app = true;
        put(f, idle);
        return;
    case 58: {
        uint32_t ocr = 0x00FF8000u;
        if (!f->idle) {
            ocr |= 0x80000000u;
            if (sdhc(f)) {
                ocr |= 0x40000000u;
            }
        }
        put(f, idle);
        put(f, (uint8_t)(ocr >> 24));
        put(f, (uint8_t)(ocr >> 16));
        put(f, (uint8_t)(ocr >> 8));
        put(f, (uint8_t)ocr);
        return;
    }
    case 59:
        f->crc_on = arg & 1;
        put(f, idle);
        return;
    default:
        break;
    }
    if (f->idle) {
        put(f, 0x05); /* not initialised yet */
        return;
    }
    uint32_t lba;
    switch (idx) {
    case 16:
        put(f, arg == 512 ? 0x00 : 0x40);
        return;
    case 9: {
        uint8_t c[16];
        csd(f, c);
        put(f, 0x00);
        put_block(f, c, 16);
        return;
    }
    case 13:
        put(f, 0x00);
        put(f, 0x00);
        return;
    case 17:
    case 18:
        if (!lba_of(f, arg, &lba)) {
            put(f, 0x20); /* address error */
            return;
        }
        put(f, 0x00);
        if (idx == 17) {
            f->reads++;
            put_block(f, f->data + (size_t)lba * 512, 512);
        } else {
            f->st = ST_READ_MULTI;
            f->addr_lba = lba;
        }
        return;
    case 24:
    case 25:
        if (!lba_of(f, arg, &lba)) {
            put(f, 0x20);
            return;
        }
        put(f, 0x00);
        f->st = ST_WRITE_WAIT;
        f->write_multi = idx == 25;
        f->addr_lba = lba;
        return;
    default:
        put(f, 0x04);
        return;
    }
}

static void write_data(sd_fake_t *f)
{
    uint16_t crc = (uint16_t)((f->wbuf[512] << 8) | f->wbuf[513]);
    bool bad = (f->crc_on && crc != sd_crc16(f->wbuf, 512)) || f->corrupt_writes > 0;
    if (f->corrupt_writes > 0) {
        f->corrupt_writes--;
    }
    if (bad) {
        put(f, 0x0B);
        f->st = f->write_multi ? ST_WRITE_WAIT : ST_CMD;
        return;
    }
    if (f->addr_lba >= f->sectors) {
        put(f, 0x0D);
        f->st = f->write_multi ? ST_WRITE_WAIT : ST_CMD;
        return;
    }
    memcpy(f->data + (size_t)f->addr_lba * 512, f->wbuf, 512);
    f->writes++;
    f->addr_lba++;
    put(f, 0x05);
    f->busy_until = f->now_us + 2 + f->write_busy_us; /* busy after the response byte */
    f->st = f->write_multi ? ST_WRITE_WAIT : ST_CMD;
}

static uint8_t byte(sd_fake_t *f, uint8_t in)
{
    f->now_us++;
    f->bytes++;
    if (!f->present || !f->selected) {
        return 0xFF;
    }
    /* Output for this clock (decided before the input byte is seen, as on a real bus). */
    uint8_t outb;
    if (!out_empty(f)) {
        outb = f->out[f->out_head];
        f->out_head = (f->out_head + 1) % (int)sizeof(f->out);
    } else if (f->now_us < f->busy_until) {
        outb = 0x00;
    } else if (f->st == ST_READ_MULTI) {
        if (f->addr_lba < f->sectors) {
            f->reads++;
            put_block(f, f->data + (size_t)f->addr_lba * 512, 512);
            f->addr_lba++;
        }
        outb = 0xFF;
    } else {
        outb = 0xFF;
    }
    /* Input */
    if (f->st == ST_WRITE_DATA) {
        f->wbuf[f->wn++] = in;
        if (f->wn == 514) {
            write_data(f);
        }
    } else if (f->st == ST_WRITE_WAIT && (in == 0xFE || in == 0xFC)) {
        f->st = ST_WRITE_DATA;
        f->wn = 0;
    } else if (f->st == ST_WRITE_WAIT && in == 0xFD && f->write_multi) {
        f->st = ST_CMD;
        f->busy_until = f->now_us + 5;
    } else if (f->cmd_n > 0 || (in & 0xC0) == 0x40) {
        f->cmd[f->cmd_n++] = in;
        if (f->cmd_n == 6) {
            f->cmd_n = 0;
            command(f);
        }
    }
    return outb;
}

/* ---- Bus ------------------------------------------------------------------------------- */

static uint64_t s_cs_since;

static void b_select(void *ctx, bool on)
{
    sd_fake_t *f = ctx;
    if (on && !f->selected) {
        s_cs_since = f->now_us;
    } else if (!on && f->selected) {
        uint32_t t = (uint32_t)(f->now_us - s_cs_since);
        if (t > f->max_cs_low_us) {
            f->max_cs_low_us = t;
        }
    }
    f->selected = on;
    if (!on) {
        f->cmd_n = 0;
    }
}

static void b_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n)
{
    sd_fake_t *f = ctx;
    for (size_t i = 0; i < n; i++) {
        uint8_t r = byte(f, tx ? tx[i] : 0xFF);
        if (rx) {
            rx[i] = r;
        }
    }
}

static void b_fast(void *ctx, bool fast)
{
    ((sd_fake_t *)ctx)->fast = fast;
}

static void b_delay(void *ctx, unsigned ms)
{
    sd_fake_t *f = ctx;
    f->now_us += (uint64_t)ms * 1000;
    f->delays++;
}

static uint32_t b_millis(void *ctx)
{
    return (uint32_t)(((sd_fake_t *)ctx)->now_us / 1000);
}

sd_bus_t sd_fake_bus(sd_fake_t *f)
{
    return (sd_bus_t){f, b_select, b_xfer, b_fast, b_delay, b_millis};
}

void sd_fake_init(sd_fake_t *f, fake_kind_t kind, uint32_t sectors)
{
    memset(f, 0, sizeof(*f));
    f->kind = kind;
    f->sectors = sectors;
    f->data = calloc(sectors, 512);
    f->present = true;
    f->idle = true;
    f->init_polls = 3;
}

void sd_fake_free(sd_fake_t *f)
{
    free(f->data);
    f->data = NULL;
}
