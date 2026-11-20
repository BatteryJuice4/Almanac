#include "sd_spi.h"

#include <string.h>

/* Commands (SD spec 7.3.1.3). 0x80 = application command (sent after CMD55). */
#define CMD0   0
#define CMD8   8
#define CMD9   9
#define CMD12  12
#define CMD16  16
#define CMD17  17
#define CMD18  18
#define CMD24  24
#define CMD25  25
#define CMD55  55
#define CMD58  58
#define CMD59  59
#define ACMD41 (0x80 | 41)

#define R1_IDLE    0x01
#define R1_ILLEGAL 0x04

#define TOKEN_START       0xFE /* single block read/write, and every block of CMD18 */
#define TOKEN_START_MULTI 0xFC /* each block of CMD25 */
#define TOKEN_STOP_MULTI  0xFD

/* Time limits (SD spec 4.6.2: read 100 ms, write 250 ms SDSC / 500 ms SDHC; ACMD41 1 s). */
#define T_READ_MS  200
#define T_WRITE_MS 500
#define T_INIT_MS  1000

/* ---- CRCs ------------------------------------------------------------------------------ */

uint8_t sd_crc7(const uint8_t *p, size_t n)
{
    uint8_t crc = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t d = p[i];
        for (int b = 0; b < 8; b++) {
            crc <<= 1;
            if ((d ^ crc) & 0x80) {
                crc ^= 0x09; /* x^7 + x^3 + 1 */
            }
            d <<= 1;
        }
    }
    return crc & 0x7F;
}

uint16_t sd_crc16(const uint8_t *p, size_t n)
{
    /* CRC-16-CCITT (x^16 + x^12 + x^5 + 1), initial value 0, a nibble at a time. */
    static const uint16_t tab[16] = {0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50A5,
                                     0x60C6, 0x70E7, 0x8108, 0x9129, 0xA14A, 0xB16B,
                                     0xC18C, 0xD1AD, 0xE1CE, 0xF1EF};
    uint16_t crc = 0;
    for (size_t i = 0; i < n; i++) {
        crc = (uint16_t)((crc << 4) ^ tab[(crc >> 12) ^ (p[i] >> 4)]);
        crc = (uint16_t)((crc << 4) ^ tab[(crc >> 12) ^ (p[i] & 0x0F)]);
    }
    return crc;
}

/* ---- Bus helpers ----------------------------------------------------------------------- */

static uint8_t rx_byte(sd_card_t *c)
{
    uint8_t b;
    c->bus->xfer(c->bus->ctx, NULL, &b, 1);
    return b;
}

static void tx_byte(sd_card_t *c, uint8_t b)
{
    c->bus->xfer(c->bus->ctx, &b, NULL, 1);
}

/* Polls until the card sends something other than `idle` (0xFF: data token wait; 0x00:
 * busy) or `ms` pass. Returns the byte, or `idle` on timeout. */
static uint8_t wait_byte(sd_card_t *c, uint8_t idle, uint32_t ms)
{
    const sd_bus_t *bus = c->bus;
    uint32_t start = bus->millis(bus->ctx);
    for (;;) {
        uint8_t b = rx_byte(c);
        if (b != idle) {
            return b;
        }
        uint32_t el = bus->millis(bus->ctx) - start;
        if (el >= ms) {
            return idle;
        }
        if (el >= 1) {
            bus->delay_ms(bus->ctx, 1); /* a long wait: let other tasks run */
        }
    }
}

static bool wait_ready(sd_card_t *c, uint32_t ms)
{
    return wait_byte(c, 0x00, ms) == 0xFF;
}

static void deselect(sd_card_t *c)
{
    c->bus->select(c->bus->ctx, false);
    rx_byte(c); /* one more clock so the card releases MISO */
}

/*
 * Sends a command and returns its R1 response (0xFF = none). The card stays selected;
 * `extra` (if not NULL) gets the 4 bytes after R1 (R3/R7). CMD12 is sent without
 * reselecting, because it interrupts a running transfer.
 */
static uint8_t send_cmd(sd_card_t *c, uint8_t cmd, uint32_t arg, uint8_t *extra)
{
    if (cmd & 0x80) {
        uint8_t r = send_cmd(c, CMD55, 0, NULL);
        if (r > R1_IDLE) {
            return r;
        }
        cmd &= 0x7F;
    }
    if (cmd != CMD12) {
        deselect(c);
        c->bus->select(c->bus->ctx, true);
        rx_byte(c);
        if (!wait_ready(c, T_WRITE_MS) && cmd != CMD0) {
            return 0xFF;
        }
    }
    uint8_t f[6] = {(uint8_t)(0x40 | cmd), (uint8_t)(arg >> 24), (uint8_t)(arg >> 16),
                    (uint8_t)(arg >> 8), (uint8_t)arg, 0};
    f[5] = (uint8_t)((sd_crc7(f, 5) << 1) | 1);
    c->bus->xfer(c->bus->ctx, f, NULL, 6);
    if (cmd == CMD12) {
        rx_byte(c); /* stuff byte: may be leftover data */
    }
    uint8_t r = 0xFF;
    for (int i = 0; i < 10 && (r & 0x80); i++) {
        r = rx_byte(c);
    }
    if (extra && !(r & 0x80)) {
        c->bus->xfer(c->bus->ctx, NULL, extra, 4);
    }
    return r;
}

/* Receives one data block after a read command. */
static int rx_block(sd_card_t *c, uint8_t *buf, size_t n)
{
    uint8_t t = wait_byte(c, 0xFF, T_READ_MS);
    if (t != TOKEN_START) {
        return t == 0xFF ? SD_E_TIMEOUT : SD_E_CMD; /* else a data error token */
    }
    c->bus->xfer(c->bus->ctx, NULL, buf, n);
    uint8_t crc[2];
    c->bus->xfer(c->bus->ctx, NULL, crc, 2);
    if (c->crc && (uint16_t)((crc[0] << 8) | crc[1]) != sd_crc16(buf, n)) {
        return SD_E_CRC;
    }
    return SD_OK;
}

/* Sends one 512-byte block after a write command. */
static int tx_block(sd_card_t *c, const uint8_t *buf, uint8_t token)
{
    if (!wait_ready(c, T_WRITE_MS)) {
        return SD_E_TIMEOUT;
    }
    tx_byte(c, token);
    c->bus->xfer(c->bus->ctx, buf, NULL, 512);
    uint16_t crc = sd_crc16(buf, 512);
    uint8_t cb[2] = {(uint8_t)(crc >> 8), (uint8_t)crc};
    c->bus->xfer(c->bus->ctx, cb, NULL, 2);
    uint8_t resp = 0xFF;
    for (int i = 0; i < 8 && resp == 0xFF; i++) {
        resp = rx_byte(c);
    }
    switch (resp & 0x1F) {
    case 0x05:
        return SD_OK; /* accepted; the card is now busy programming */
    case 0x0B:
        return SD_E_CRC;
    default:
        return SD_E_WRITE;
    }
}

/* ---- Initialisation -------------------------------------------------------------------- */

static uint32_t csd_sectors(const uint8_t *csd)
{
    if ((csd[0] >> 6) == 1) { /* CSD version 2.0 (SDHC/SDXC): C_SIZE [69:48] */
        uint32_t c_size = ((uint32_t)(csd[7] & 0x3F) << 16) | ((uint32_t)csd[8] << 8) | csd[9];
        return (c_size + 1) * 1024;
    }
    /* CSD version 1.0: C_SIZE [73:62], C_SIZE_MULT [49:47], READ_BL_LEN [83:80] */
    uint32_t read_bl_len = csd[5] & 0x0F;
    uint32_t c_size = ((uint32_t)(csd[6] & 3) << 10) | ((uint32_t)csd[7] << 2) | (csd[8] >> 6);
    uint32_t mult = ((uint32_t)(csd[9] & 3) << 1) | (csd[10] >> 7);
    int shift = (int)(mult + 2 + read_bl_len) - 9;
    return shift >= 0 ? (c_size + 1) << shift : 0;
}

/* Repeats ACMD41 until the card leaves the idle state. */
static uint8_t wait_init(sd_card_t *c, uint32_t arg)
{
    const sd_bus_t *bus = c->bus;
    uint32_t start = bus->millis(bus->ctx);
    for (;;) {
        uint8_t r = send_cmd(c, ACMD41, arg, NULL);
        if (r != R1_IDLE || bus->millis(bus->ctx) - start >= T_INIT_MS) {
            return r;
        }
        bus->delay_ms(bus->ctx, 1);
    }
}

static int init(sd_card_t *c)
{
    const sd_bus_t *bus = c->bus;
    bus->set_fast(bus->ctx, false);
    bus->select(bus->ctx, false);
    for (int i = 0; i < 10; i++) {
        rx_byte(c); /* >= 74 clocks with CS high */
    }
    uint8_t r = 0xFF;
    for (int i = 0; i < 5 && r != R1_IDLE; i++) {
        r = send_cmd(c, CMD0, 0, NULL);
        if (r != R1_IDLE) {
            bus->delay_ms(bus->ctx, 10);
        }
    }
    if (r != R1_IDLE) {
        return SD_E_NOCARD;
    }
    uint8_t r7[4];
    r = send_cmd(c, CMD8, 0x1AA, r7);
    if (r == R1_IDLE) {
        /* Version 2.00 or later: check the voltage range and the echoed pattern. */
        if ((r7[2] & 0x0F) != 0x01 || r7[3] != 0xAA) {
            return SD_E_UNUSABLE;
        }
        if (wait_init(c, 1u << 30) != 0) { /* HCS: we handle high capacity */
            return SD_E_UNUSABLE;
        }
        uint8_t ocr[4];
        if (send_cmd(c, CMD58, 0, ocr) != 0) {
            return SD_E_CMD;
        }
        c->type = (ocr[0] & 0x40) ? SD_TYPE_SDHC : SD_TYPE_SDSC_V2;
    } else if (r == (R1_IDLE | R1_ILLEGAL)) {
        /* Version 1.x: no CMD8. An MMC card would reject ACMD41 too. */
        if (wait_init(c, 0) != 0) {
            return SD_E_UNUSABLE;
        }
        c->type = SD_TYPE_SDSC_V1;
    } else {
        return SD_E_UNUSABLE;
    }
    if (c->type != SD_TYPE_SDHC && send_cmd(c, CMD16, 512, NULL) != 0) {
        return SD_E_CMD;
    }
    c->crc = send_cmd(c, CMD59, 1, NULL) == 0;
    uint8_t csd[16];
    if (send_cmd(c, CMD9, 0, NULL) != 0 || rx_block(c, csd, 16) != SD_OK) {
        return SD_E_CMD;
    }
    c->sectors = csd_sectors(csd);
    if (c->sectors == 0) {
        return SD_E_UNUSABLE;
    }
    bus->set_fast(bus->ctx, true);
    return SD_OK;
}

int sd_init(sd_card_t *c, const sd_bus_t *bus)
{
    memset(c, 0, sizeof(*c));
    c->bus = bus;
    int rc = init(c);
    deselect(c);
    if (rc != SD_OK) {
        c->type = SD_TYPE_NONE;
        c->sectors = 0;
    }
    return rc;
}

/* ---- Data ------------------------------------------------------------------------------ */

static uint32_t addr(const sd_card_t *c, uint32_t lba)
{
    return c->type == SD_TYPE_SDHC ? lba : lba * 512u;
}

static int read_once(sd_card_t *c, uint32_t lba, uint8_t *buf, uint32_t count)
{
    int rc = SD_OK;
    if (count == 1) {
        rc = send_cmd(c, CMD17, addr(c, lba), NULL) == 0 ? rx_block(c, buf, 512) : SD_E_CMD;
    } else if (send_cmd(c, CMD18, addr(c, lba), NULL) != 0) {
        rc = SD_E_CMD;
    } else {
        for (uint32_t i = 0; i < count && rc == SD_OK; i++) {
            rc = rx_block(c, buf + i * 512u, 512);
        }
        send_cmd(c, CMD12, 0, NULL);
        if (!wait_ready(c, T_WRITE_MS) && rc == SD_OK) {
            rc = SD_E_TIMEOUT;
        }
    }
    deselect(c);
    return rc;
}

static int write_once(sd_card_t *c, uint32_t lba, const uint8_t *buf, uint32_t count)
{
    int rc;
    if (count == 1) {
        rc = send_cmd(c, CMD24, addr(c, lba), NULL) == 0 ? tx_block(c, buf, TOKEN_START)
                                                          : SD_E_CMD;
    } else if (send_cmd(c, CMD25, addr(c, lba), NULL) != 0) {
        rc = SD_E_CMD;
    } else {
        rc = SD_OK;
        for (uint32_t i = 0; i < count && rc == SD_OK; i++) {
            rc = tx_block(c, buf + i * 512u, TOKEN_START_MULTI);
        }
        /* The stop token ends the transfer, after an error too. */
        if (wait_ready(c, T_WRITE_MS)) {
            tx_byte(c, TOKEN_STOP_MULTI);
            rx_byte(c);
        } else if (rc == SD_OK) {
            rc = SD_E_TIMEOUT;
        }
    }
    deselect(c);
    return rc;
}

int sd_read(sd_card_t *c, uint32_t lba, uint8_t *buf, uint32_t count)
{
    if (c->type == SD_TYPE_NONE || count == 0 || lba + count > c->sectors || lba + count < lba) {
        return SD_E_PARAM;
    }
    int rc = read_once(c, lba, buf, count);
    if (rc == SD_E_CRC) {
        c->crc_errors++;
        rc = read_once(c, lba, buf, count);
    }
    return rc;
}

int sd_write(sd_card_t *c, uint32_t lba, const uint8_t *buf, uint32_t count)
{
    if (c->type == SD_TYPE_NONE || count == 0 || lba + count > c->sectors || lba + count < lba) {
        return SD_E_PARAM;
    }
    int rc = write_once(c, lba, buf, count);
    if (rc == SD_E_CRC) {
        c->crc_errors++;
        rc = write_once(c, lba, buf, count);
    }
    return rc;
}

int sd_sync(sd_card_t *c)
{
    if (c->type == SD_TYPE_NONE) {
        return SD_E_PARAM;
    }
    c->bus->select(c->bus->ctx, true);
    rx_byte(c);
    bool ok = wait_ready(c, T_WRITE_MS);
    deselect(c);
    return ok ? SD_OK : SD_E_TIMEOUT;
}
