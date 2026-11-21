#include "apps/ir/ir_code.h"

#define NEC_HDR_MARK  9000
#define NEC_HDR_SPACE 4500
#define NEC_BIT_MARK  560
#define NEC_ZERO      560
#define NEC_ONE       1690
#define GLITCH_US     80

static bool near(uint16_t got, uint32_t want)
{
    return got >= want * 7 / 10 && got <= want * 13 / 10;
}

bool ir_nec_decode(const hal_ir_code_t *code, uint32_t *out)
{
    if (code->count < IR_NEC_LEN || !near(code->us[0], NEC_HDR_MARK) ||
        !near(code->us[1], NEC_HDR_SPACE)) {
        return false;
    }
    uint32_t bits = 0;
    for (int i = 0; i < 32; i++) {
        uint16_t mark = code->us[2 + 2 * i], space = code->us[3 + 2 * i];
        if (!near(mark, NEC_BIT_MARK)) {
            return false;
        }
        if (near(space, NEC_ONE)) {
            bits = bits << 1 | 1u;
        } else if (near(space, NEC_ZERO)) {
            bits <<= 1;
        } else {
            return false;
        }
    }
    if (!near(code->us[66], NEC_BIT_MARK)) {
        return false;
    }
    *out = bits;
    return true;
}

void ir_nec_encode(uint32_t bits, hal_ir_code_t *code)
{
    code->carrier = 38000;
    code->us[0] = NEC_HDR_MARK;
    code->us[1] = NEC_HDR_SPACE;
    for (int i = 0; i < 32; i++) {
        code->us[2 + 2 * i] = NEC_BIT_MARK;
        code->us[3 + 2 * i] = (bits >> (31 - i)) & 1u ? NEC_ONE : NEC_ZERO;
    }
    code->us[66] = NEC_BIT_MARK;
    code->count = IR_NEC_LEN;
}

int ir_code_clean(hal_ir_code_t *code)
{
    int n = 0;
    for (int i = 0; i < code->count; i++) {
        uint16_t t = code->us[i];
        if (t < GLITCH_US && n > 0 && i + 1 < code->count) {
            /* A glitch splits one mark (or space) in two: join it and the next to the
             * previous of the same kind. */
            uint32_t sum = (uint32_t)code->us[n - 1] + t + code->us[i + 1];
            code->us[n - 1] = sum > UINT16_MAX ? UINT16_MAX : (uint16_t)sum;
            i++;
            continue;
        }
        code->us[n++] = t;
    }
    if (n % 2 == 0 && n > 0) {
        n--; /* a code ends with a mark */
    }
    code->count = (uint16_t)n;
    return n;
}
