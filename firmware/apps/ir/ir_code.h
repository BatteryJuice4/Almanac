/*
 * ir_code.h — recognising and building IR codes (no hardware, no files).
 *
 * NEC (the most common TV and audio protocol): a 9 ms mark and 4.5 ms space, then 32
 * bits, each a 560 us mark followed by a 560 us (0) or 1690 us (1) space, then a final
 * 560 us mark. The 32 bits are written as one hex number with the first bit sent as its
 * top bit, the way remote-code lists print them (LG TV power is 0x20DF10EF).
 */
#ifndef PDA_APP_IR_CODE_H
#define PDA_APP_IR_CODE_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"

#define IR_NEC_LEN 67 /* marks + spaces in a NEC frame */

/* True if `code` is a NEC frame (timings within 30%); *out gets the 32 bits. */
bool ir_nec_decode(const hal_ir_code_t *code, uint32_t *out);
/* Fills `code` with the NEC frame for `bits` on 38 kHz. */
void ir_nec_encode(uint32_t bits, hal_ir_code_t *code);

/* Drops a trailing space and marks or spaces too short to be real (receiver glitches
 * under 80 us, merged into their neighbours). Returns the new count. */
int ir_code_clean(hal_ir_code_t *code);

#endif /* PDA_APP_IR_CODE_H */
