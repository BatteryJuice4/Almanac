/*
 * nfc_emu.h — acting as a tag: answers a reader's frames from an nfc_tag_t. Used by the
 * NFC driver (hal_nfc_listen, called from its own context) and by the simulator's fake
 * tags, so the readers in os/nfc_read.c are tested against the very code that emulates.
 *
 * Type 2 (NTAG/Ultralight): READ, FAST_READ, WRITE, GET_VERSION, READ_SIG, HALT.
 * Type 4 (ISO-DEP): RATS, I/R/S blocks (chained commands accepted), and the NDEF
 * application: SELECT, READ BINARY, UPDATE BINARY on the capability and NDEF files.
 *
 * No allocation, no blocking, no logging: safe in the driver's context.
 */
#ifndef PDA_OS_NFC_EMU_H
#define PDA_OS_NFC_EMU_H

#include <stdbool.h>
#include <stdint.h>

#include "os/nfc_tag.h"

#define NFC_EMU_FRAME 260 /* largest frame (FSD 256 + PCB and CRC room) */

typedef struct {
    nfc_tag_t *tag;
    bool read_only; /* writes refused (a saved tag acted as for others to read) */
    bool written;   /* the reader changed the memory */
    bool selected;  /* the reader talked to us since nfc_emu_init */
    /* ISO-DEP */
    bool active;
    uint8_t file; /* 0 none, 1 capability container, 2 NDEF */
    bool app;
    uint8_t last[NFC_EMU_FRAME];
    int last_len;
    uint8_t cmd[2 * NFC_EMU_FRAME];
    int cmd_len;
} nfc_emu_t;

void nfc_emu_init(nfc_emu_t *e, nfc_tag_t *tag, bool read_only);
/* The target to give hal_nfc_listen() for this tag. */
void nfc_emu_target(const nfc_tag_t *tag, hal_nfc_target_t *out);
/* A hal_nfc_responder_t; ctx is the nfc_emu_t. */
int nfc_emu_respond(void *ctx, const uint8_t *rx, int rx_bits, uint8_t *tx, int tx_cap,
                    unsigned *flags);

/* Makes `t` a Type 4 tag holding `msg` (for beaming and for acting as NDEF data). False
 * if it does not fit. */
bool nfc_emu_make_t4(nfc_tag_t *t, const uint8_t *msg, uint32_t len);

#endif
