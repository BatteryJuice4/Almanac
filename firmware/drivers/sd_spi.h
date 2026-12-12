/*
 * sd_spi.h — SD / SDHC / SDXC memory cards in SPI mode.
 *
 * Follows the SD Physical Layer Simplified Specification v9.10, chapter 7 (SPI mode):
 * power-up clocks and CMD0 (7.2.1), CMD8 voltage check and ACMD41 initialisation
 * (7.2.1, figure 7-2), CMD58 OCR for the addressing mode (CCS bit), CMD9 CSD for the
 * capacity (5.3), single/multiple block reads and writes with data tokens (7.3.3) and
 * CRC checking switched on with CMD59 (7.2.2). Version 1 cards (byte addressing) are
 * handled; MMC cards are not.
 *
 * The driver is plain C over a small bus interface (sd_bus_t), so the host tests run it
 * against a simulated card (tests/unit/sd_fake.c). The RP2350 bus is drivers/card_sd.c.
 * No allocation. While the card is busy the driver polls the bus; after the first
 * millisecond it sleeps 1 ms between polls (bus->delay_ms) so other tasks run.
 *
 * UNTESTED ON HARDWARE: verified only against the simulated card so far.
 */
#ifndef PDA_DRV_SD_SPI_H
#define PDA_DRV_SD_SPI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    void *ctx;
    /* Chip select (true = selected, CS low). */
    void (*select)(void *ctx, bool on);
    /* Full-duplex transfer: sends tx (or 0xFF bytes if NULL), stores what comes back in
     * rx (if not NULL). */
    void (*xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, size_t n);
    /* false: <= 400 kHz for initialisation; true: the fast data clock. */
    void (*set_fast)(void *ctx, bool fast);
    void (*delay_ms)(void *ctx, unsigned ms);
    uint32_t (*millis)(void *ctx);
} sd_bus_t;

enum {
    SD_OK = 0,
    SD_E_NOCARD = -1,  /* no answer to CMD0 */
    SD_E_UNUSABLE = -2, /* wrong voltage, MMC, or a card that never leaves idle */
    SD_E_TIMEOUT = -3,
    SD_E_CRC = -4,     /* data CRC wrong (after one retry) */
    SD_E_WRITE = -5,   /* card rejected the data */
    SD_E_CMD = -6,     /* a command was rejected */
    SD_E_PARAM = -7,
};

enum { SD_TYPE_NONE, SD_TYPE_SDSC_V1, SD_TYPE_SDSC_V2, SD_TYPE_SDHC };

typedef struct {
    const sd_bus_t *bus;
    uint8_t type;      /* SD_TYPE_* */
    bool crc;          /* CRC checking is on */
    uint32_t sectors;  /* capacity in 512-byte sectors */
    uint32_t crc_errors; /* reads/writes repeated after a CRC error (diagnostics) */
} sd_card_t;

/* Initialises the card (it must have been powered for >= 1 ms). */
int sd_init(sd_card_t *c, const sd_bus_t *bus);
int sd_read(sd_card_t *c, uint32_t lba, uint8_t *buf, uint32_t count);
int sd_write(sd_card_t *c, uint32_t lba, const uint8_t *buf, uint32_t count);
/* Waits until the card has finished programming. */
int sd_sync(sd_card_t *c);

/* Exposed for the tests. */
uint8_t sd_crc7(const uint8_t *p, size_t n);
uint16_t sd_crc16(const uint8_t *p, size_t n);

#endif /* PDA_DRV_SD_SPI_H */
