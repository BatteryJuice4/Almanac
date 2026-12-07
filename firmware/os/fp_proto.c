#include "os/fp_proto.h"

#include <string.h>

int fp_build(uint32_t addr, uint8_t pid, const uint8_t *content, int len, uint8_t *out)
{
    if (len < 0 || len > FP_CONTENT_MAX) {
        return 0;
    }
    out[0] = 0xEF;
    out[1] = 0x01;
    out[2] = (uint8_t)(addr >> 24);
    out[3] = (uint8_t)(addr >> 16);
    out[4] = (uint8_t)(addr >> 8);
    out[5] = (uint8_t)addr;
    out[6] = pid;
    uint16_t n = (uint16_t)(len + 2);
    fp_put16(out + 7, n);
    uint16_t sum = (uint16_t)(pid + (n >> 8) + (n & 0xFF));
    for (int i = 0; i < len; i++) {
        out[9 + i] = content[i];
        sum = (uint16_t)(sum + content[i]);
    }
    fp_put16(out + 9 + len, sum);
    return 11 + len;
}

void fp_rx_init(fp_rx_t *r, uint32_t addr)
{
    memset(r, 0, sizeof(*r));
    r->addr = addr;
}

/* States: 0 = 0xEF, 1 = 0x01, 2..5 address, 6 kind, 7..8 length, 9 contents, 10..11 sum */
bool fp_rx_byte(fp_rx_t *r, uint8_t b)
{
    switch (r->state) {
    case 0:
        if (b == 0xEF) {
            r->state = 1;
        } else if (b == FP_READY_BYTE) {
            r->p.pid = 0;
            r->p.len = 0;
            return true;
        }
        return false;
    case 1:
        r->state = b == 0x01 ? 2 : (b == 0xEF ? 1 : 0);
        return false;
    case 2:
    case 3:
    case 4:
    case 5:
        if (b != (uint8_t)(r->addr >> (8 * (5 - r->state)))) {
            r->state = b == 0xEF ? 1 : 0; /* another module's, or noise */
            r->bad++;
            return false;
        }
        r->state++;
        return false;
    case 6:
        r->p.pid = b;
        r->sum = b;
        r->state = 7;
        return false;
    case 7:
        r->need = b << 8;
        r->sum = (uint16_t)(r->sum + b);
        r->state = 8;
        return false;
    case 8:
        r->need |= b;
        r->sum = (uint16_t)(r->sum + b);
        if (r->need < 2 || r->need - 2 > FP_CONTENT_MAX) {
            r->state = 0;
            r->bad++;
            return false;
        }
        r->need -= 2;
        r->p.len = 0;
        r->state = r->need ? 9 : 10;
        return false;
    case 9:
        r->p.content[r->p.len++] = b;
        r->sum = (uint16_t)(r->sum + b);
        if (r->p.len == r->need) {
            r->state = 10;
        }
        return false;
    case 10:
        r->got_sum = (uint16_t)(b << 8);
        r->state = 11;
        return false;
    default:
        r->got_sum |= b;
        r->state = 0;
        if (r->got_sum != r->sum) {
            r->bad++;
            return false;
        }
        return true;
    }
}
