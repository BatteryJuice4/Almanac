/*
 * rv32.h — a small RV32IMAC interpreter (user mode, little-endian) for running native apps'
 * RISC-V code in a test. From the RISC-V unprivileged specification. Memory is one block at
 * `base`; a jump outside it ends rv_run(), with the address in pc (the test plays the system's
 * functions that way). Anything illegal or out of bounds sets `bad`.
 */
#ifndef TEST_RV32_H
#define TEST_RV32_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint32_t x[32], pc;
    uint8_t *mem;
    uint32_t base, size;
    uint64_t steps;
    const char *bad; /* what went wrong */
    uint32_t reserved; /* lr.w's address */
} rv_t;

static uint8_t *rv_at(rv_t *c, uint32_t a, uint32_t n)
{
    static uint8_t junk[8];
    if (a < c->base || a - c->base > c->size - n) {
        c->bad = "memory access out of bounds";
        return junk;
    }
    return c->mem + (a - c->base);
}

static uint32_t rv_load(rv_t *c, uint32_t a, int n)
{
    uint32_t v = 0;
    if (a % (uint32_t)n) {
        c->bad = "misaligned load";
        return 0;
    }
    memcpy(&v, rv_at(c, a, (uint32_t)n), (size_t)n);
    return v;
}

static void rv_store(rv_t *c, uint32_t a, uint32_t v, int n)
{
    if (a % (uint32_t)n) {
        c->bad = "misaligned store";
        return;
    }
    memcpy(rv_at(c, a, (uint32_t)n), &v, (size_t)n);
}

static int32_t rv_sx(uint32_t v, int bits)
{
    return (int32_t)(v << (32 - bits)) >> (32 - bits);
}

static uint32_t rv_bits(uint32_t v, int hi, int lo)
{
    return v >> lo & ((1u << (hi - lo + 1)) - 1u);
}

/* Encodings the compressed instructions expand to. */
static uint32_t rv_i(int32_t imm, uint32_t rs1, uint32_t f3, uint32_t rd, uint32_t op)
{
    return ((uint32_t)imm & 0xFFFu) << 20 | rs1 << 15 | f3 << 12 | rd << 7 | op;
}
static uint32_t rv_r(uint32_t f7, uint32_t rs2, uint32_t rs1, uint32_t f3, uint32_t rd)
{
    return f7 << 25 | rs2 << 20 | rs1 << 15 | f3 << 12 | rd << 7 | 0x33;
}
static uint32_t rv_s(uint32_t imm, uint32_t rs2, uint32_t rs1)
{
    return rv_bits(imm, 11, 5) << 25 | rs2 << 20 | rs1 << 15 | 2u << 12 | rv_bits(imm, 4, 0) << 7 |
           0x23;
}
static uint32_t rv_j(int32_t o, uint32_t rd)
{
    uint32_t v = (uint32_t)o;
    return rv_bits(v, 20, 20) << 31 | rv_bits(v, 10, 1) << 21 | rv_bits(v, 11, 11) << 20 |
           rv_bits(v, 19, 12) << 12 | rd << 7 | 0x6F;
}
static uint32_t rv_b(int32_t o, uint32_t rs1, uint32_t f3)
{
    uint32_t v = (uint32_t)o;
    return rv_bits(v, 12, 12) << 31 | rv_bits(v, 10, 5) << 25 | rs1 << 15 | f3 << 12 |
           rv_bits(v, 4, 1) << 8 | rv_bits(v, 11, 11) << 7 | 0x63;
}

/* A 16-bit instruction as its 32-bit one; 0 if there is none. */
static uint32_t rv_expand(uint32_t h)
{
    uint32_t f3 = rv_bits(h, 15, 13), rd = rv_bits(h, 11, 7), rs2 = rv_bits(h, 6, 2);
    uint32_t r1 = 8 + rv_bits(h, 9, 7), r2 = 8 + rv_bits(h, 4, 2);
    int32_t imm6 = rv_sx(rv_bits(h, 12, 12) << 5 | rs2, 6);
    uint32_t lw = rv_bits(h, 5, 5) << 6 | rv_bits(h, 12, 10) << 3 | rv_bits(h, 6, 6) << 2;
    int32_t j = rv_sx(rv_bits(h, 12, 12) << 11 | rv_bits(h, 8, 8) << 10 | rv_bits(h, 10, 9) << 8 |
                          rv_bits(h, 6, 6) << 7 | rv_bits(h, 7, 7) << 6 | rv_bits(h, 2, 2) << 5 |
                          rv_bits(h, 11, 11) << 4 | rv_bits(h, 5, 3) << 1,
                      12);
    int32_t b = rv_sx(rv_bits(h, 12, 12) << 8 | rv_bits(h, 6, 5) << 6 | rv_bits(h, 2, 2) << 5 |
                          rv_bits(h, 11, 10) << 3 | rv_bits(h, 4, 3) << 1,
                      9);
    switch ((h & 3) << 3 | f3) {
    case 0: { /* c.addi4spn */
        uint32_t u = rv_bits(h, 10, 7) << 6 | rv_bits(h, 12, 11) << 4 | rv_bits(h, 5, 5) << 3 |
                     rv_bits(h, 6, 6) << 2;
        return u ? rv_i((int32_t)u, 2, 0, r2, 0x13) : 0;
    }
    case 2: return rv_i((int32_t)lw, r1, 2, r2, 0x03);
    case 6: return rv_s(lw, r2, r1);
    case 8: return rv_i(imm6, rd, 0, rd, 0x13);
    case 9: return rv_j(j, 1);
    case 10: return rv_i(imm6, 0, 0, rd, 0x13);
    case 11:
        if (rd == 2) {
            int32_t v = rv_sx(rv_bits(h, 12, 12) << 9 | rv_bits(h, 4, 3) << 7 |
                                  rv_bits(h, 5, 5) << 6 | rv_bits(h, 2, 2) << 5 |
                                  rv_bits(h, 6, 6) << 4,
                              10);
            return v ? rv_i(v, 2, 0, 2, 0x13) : 0;
        }
        return imm6 ? (uint32_t)imm6 << 12 | rd << 7 | 0x37 : 0;
    case 12: {
        uint32_t k = rv_bits(h, 11, 10), sh = rv_bits(h, 6, 2);
        static const struct { uint8_t f7, f3; } op[] = {{0x20, 0}, {0, 4}, {0, 6}, {0, 7}};
        if (k < 2) {
            return h & 1u << 12 ? 0 : rv_i((int32_t)(sh | (k ? 0x400u : 0)), r1, 5, r1, 0x13);
        }
        if (k == 2) {
            return rv_i(imm6, r1, 7, r1, 0x13);
        }
        return h & 1u << 12 ? 0 : rv_r(op[rv_bits(h, 6, 5)].f7, r2, r1, op[rv_bits(h, 6, 5)].f3, r1);
    }
    case 13: return rv_j(j, 0);
    case 14: return rv_b(b, r1, 0);
    case 15: return rv_b(b, r1, 1);
    case 16: return h & 1u << 12 ? 0 : rv_i((int32_t)rs2, rd, 1, rd, 0x13);
    case 18:
        return rd ? rv_i((int32_t)(rv_bits(h, 3, 2) << 6 | rv_bits(h, 12, 12) << 5 |
                                   rv_bits(h, 6, 4) << 2),
                         2, 2, rd, 0x03)
                  : 0;
    case 20:
        if (rs2) {
            return rv_r(0, rs2, h & 1u << 12 ? rd : 0, 0, rd);
        }
        return rd ? rv_i(0, rd, 0, h & 1u << 12 ? 1 : 0, 0x67) : 0;
    case 22: return rv_s(rv_bits(h, 8, 7) << 6 | rv_bits(h, 12, 9) << 2, rs2, 2);
    default: return 0;
    }
}

static uint32_t rv_muldiv(uint32_t f3, uint32_t a, uint32_t b)
{
    int32_t sa = (int32_t)a, sb = (int32_t)b;
    bool over = a == 0x80000000u && sb == -1;
    switch (f3) {
    case 0: return a * b;
    case 1: return (uint32_t)((uint64_t)((int64_t)sa * sb) >> 32);
    case 2: return (uint32_t)((uint64_t)((int64_t)sa * (int64_t)(uint64_t)b) >> 32);
    case 3: return (uint32_t)((uint64_t)a * b >> 32);
    case 4: return !b ? 0xFFFFFFFFu : over ? a : (uint32_t)(sa / sb);
    case 5: return !b ? 0xFFFFFFFFu : a / b;
    case 6: return !b ? a : over ? 0 : (uint32_t)(sa % sb);
    default: return !b ? a : a % b;
    }
}

static uint32_t rv_alu(rv_t *c, uint32_t f3, bool alt, uint32_t a, uint32_t b)
{
    (void)c;
    switch (f3) {
    case 0: return alt ? a - b : a + b;
    case 1: return a << (b & 31);
    case 2: return (int32_t)a < (int32_t)b;
    case 3: return a < b;
    case 4: return a ^ b;
    case 5: return alt ? (uint32_t)((int32_t)a >> (b & 31)) : a >> (b & 31);
    case 6: return a | b;
    default: return a & b;
    }
}

static void rv_step(rv_t *c)
{
    uint32_t w = rv_load(c, c->pc, 2), len = 2;
    if ((w & 3) == 3) {
        w |= rv_load(c, c->pc + 2, 2) << 16;
        len = 4;
    } else {
        w = rv_expand(w);
    }
    uint32_t op = w & 0x7F, rd = rv_bits(w, 11, 7), f3 = rv_bits(w, 14, 12), f7 = w >> 25;
    uint32_t a = c->x[rv_bits(w, 19, 15)], b = c->x[rv_bits(w, 24, 20)], next = c->pc + len, r = 0;
    int32_t imm = (int32_t)w >> 20;
    bool write = true;
    switch (op) {
    case 0x37: r = w & 0xFFFFF000u; break;
    case 0x17: r = c->pc + (w & 0xFFFFF000u); break;
    case 0x6F:
        r = next;
        next = c->pc + (uint32_t)rv_sx(rv_bits(w, 31, 31) << 20 | rv_bits(w, 19, 12) << 12 |
                                           rv_bits(w, 20, 20) << 11 | rv_bits(w, 30, 21) << 1,
                                       21);
        break;
    case 0x67:
        r = next;
        next = (a + (uint32_t)imm) & ~1u;
        break;
    case 0x63: {
        static const uint8_t cmp[] = {0, 0, 9, 9, 2, 2, 3, 3};
        bool yes = f3 < 2 ? a == b : cmp[f3] == 9 ? false : rv_alu(c, cmp[f3], false, a, b) != 0;
        c->bad = cmp[f3] == 9 ? "illegal branch" : c->bad;
        if (yes != (f3 & 1)) {
            next = c->pc + (uint32_t)rv_sx(rv_bits(w, 31, 31) << 12 | rv_bits(w, 7, 7) << 11 |
                                               rv_bits(w, 30, 25) << 5 | rv_bits(w, 11, 8) << 1,
                                           13);
        }
        write = false;
        break;
    }
    case 0x03:
        r = rv_load(c, a + (uint32_t)imm, 1 << (f3 & 3));
        r = f3 == 0 ? (uint32_t)rv_sx(r, 8) : f3 == 1 ? (uint32_t)rv_sx(r, 16) : r;
        c->bad = (f3 & 3) == 3 || f3 == 6 ? "illegal load" : c->bad;
        break;
    case 0x23:
        rv_store(c, a + (uint32_t)(((int32_t)w >> 25 << 5) | (int32_t)rd), b, 1 << f3);
        c->bad = f3 > 2 ? "illegal store" : c->bad;
        write = false;
        break;
    case 0x13: r = rv_alu(c, f3, f3 == 5 && (f7 & 0x20), a, (uint32_t)imm); break;
    case 0x33: r = f7 == 1 ? rv_muldiv(f3, a, b) : rv_alu(c, f3, f7 == 0x20, a, b); break;
    case 0x0F: write = false; break; /* fence */
    case 0x2F: {                     /* atomics: there is only one thread */
        uint32_t f5 = f7 >> 2;
        r = rv_load(c, a, 4);
        if (f5 == 2) {
            c->reserved = a;
        } else if (f5 == 3) {
            r = c->reserved != a;
            if (!r) {
                rv_store(c, a, b, 4);
            }
            c->reserved = 0;
        } else {
            uint32_t v = f5 == 1    ? b
                         : f5 == 0  ? r + b
                         : f5 == 4  ? r ^ b
                         : f5 == 12 ? (r & b)
                         : f5 == 8  ? (r | b)
                         : f5 == 16 ? ((int32_t)r < (int32_t)b ? r : b)
                         : f5 == 20 ? ((int32_t)r > (int32_t)b ? r : b)
                         : f5 == 24 ? (r < b ? r : b)
                                    : (r > b ? r : b);
            rv_store(c, a, v, 4);
        }
        break;
    }
    default: c->bad = "illegal instruction"; return;
    }
    if (write && rd) {
        c->x[rd] = r;
    }
    if (!c->bad) {
        c->pc = next;
    }
    c->steps++;
}

/* Runs until it jumps out of memory or something is wrong. */
static void rv_run(rv_t *c, uint64_t most)
{
    uint64_t end = c->steps + most;
    while (!c->bad && c->pc >= c->base && c->pc - c->base < c->size) {
        if (c->steps >= end) {
            c->bad = "runs for ever";
            break;
        }
        rv_step(c);
    }
}

#endif
