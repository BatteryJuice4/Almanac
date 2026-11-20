/*
 * sd_fake.h — a simulated SD card on an SPI bus, byte by byte, for testing sd_spi.c.
 *
 * Implements the SPI-mode command set the driver uses (CMD0/8/9/12/13/16/17/18/24/25/
 * 55/58/59, ACMD41), CRC7 and CRC16 checks, data tokens, busy signalling and a few
 * faults. Time is simulated: every byte costs 1 us and delay_ms() moves the clock.
 */
#ifndef PDA_TEST_SD_FAKE_H
#define PDA_TEST_SD_FAKE_H

#include <stdbool.h>
#include <stdint.h>

#include "drivers/sd_spi.h"

typedef enum { FAKE_SDHC, FAKE_SDSC_V2, FAKE_SDSC_V1, FAKE_MMC, FAKE_LOW_VOLTAGE } fake_kind_t;

typedef struct {
    /* Setup */
    fake_kind_t kind;
    uint32_t sectors;
    uint8_t *data; /* sectors * 512 */
    bool present;
    int init_polls;          /* ACMD41 calls before the card is ready */
    uint32_t write_busy_us;  /* programming time per block */
    /* Faults */
    int corrupt_reads;  /* the next N data blocks sent have a wrong CRC */
    int corrupt_writes; /* the next N received blocks count as CRC errors */
    /* Statistics */
    uint64_t now_us;
    uint32_t bytes, delays, cmds, reads, writes;
    uint32_t max_cs_low_us;
    /* State (private) */
    bool selected, idle, app, crc_on;
    uint8_t cmd[6];
    int cmd_n;
    uint8_t out[600];
    int out_head, out_tail;
    uint64_t busy_until;
    enum { ST_CMD, ST_READ_MULTI, ST_WRITE_WAIT, ST_WRITE_DATA } st;
    bool write_multi;
    uint32_t addr_lba;
    uint8_t wbuf[514];
    int wn;
    bool fast;
} sd_fake_t;

void sd_fake_init(sd_fake_t *f, fake_kind_t kind, uint32_t sectors);
void sd_fake_free(sd_fake_t *f);
/* A bus whose ctx is `f`. */
sd_bus_t sd_fake_bus(sd_fake_t *f);

#endif
