/*
 * bench.c — the fixed workload of bench.h. Our own code; no allocation, about 3 KB of
 * stack.
 */
#include "os/bench.h"

#include <stddef.h>

#define LIST_N 64
#define MAT_N 10
#define BUF_N 256

typedef struct node {
    struct node *next;
    int32_t key;
    int32_t val;
} node_t;

static uint32_t s_seed;

static uint32_t rnd(void)
{
    s_seed = s_seed * 1103515245u + 12345u;
    return s_seed >> 8;
}

/* A list: built in random order, sorted by insertion, searched, reversed. */
static uint32_t do_list(void)
{
    node_t pool[LIST_N];
    node_t *head = NULL;
    for (int i = 0; i < LIST_N; i++) {
        node_t *n = &pool[i];
        n->key = (int32_t)(rnd() & 0x3FF);
        n->val = i;
        node_t **p = &head;
        while (*p && (*p)->key < n->key) {
            p = &(*p)->next;
        }
        n->next = *p;
        *p = n;
    }
    uint32_t sum = 0;
    for (int k = 0; k < 16; k++) {
        int32_t want = (int32_t)(rnd() & 0x3FF);
        for (node_t *n = head; n; n = n->next) {
            if (n->key >= want) {
                sum += (uint32_t)n->val;
                break;
            }
        }
    }
    node_t *rev = NULL;
    while (head) {
        node_t *n = head;
        head = n->next;
        n->next = rev;
        rev = n;
    }
    return sum + (uint32_t)rev->key;
}

static uint32_t do_matrix(void)
{
    int32_t a[MAT_N][MAT_N], b[MAT_N][MAT_N], c[MAT_N][MAT_N];
    for (int i = 0; i < MAT_N; i++) {
        for (int j = 0; j < MAT_N; j++) {
            a[i][j] = (int32_t)(rnd() & 0xFF) - 128;
            b[i][j] = (int32_t)(rnd() & 0xFF) - 128;
        }
    }
    uint32_t sum = 0;
    for (int i = 0; i < MAT_N; i++) {
        for (int j = 0; j < MAT_N; j++) {
            int32_t s = 0;
            for (int k = 0; k < MAT_N; k++) {
                s += a[i][k] * b[k][j];
            }
            c[i][j] = s;
            sum += (uint32_t)s;
        }
    }
    return sum ^ (uint32_t)c[MAT_N - 1][0];
}

static uint32_t do_crc(void)
{
    uint8_t buf[BUF_N];
    for (int i = 0; i < BUF_N; i++) {
        buf[i] = (uint8_t)rnd();
    }
    uint16_t crc = 0xFFFF;
    for (int i = 0; i < BUF_N; i++) {
        crc ^= (uint16_t)(buf[i] << 8);
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

/* Words, numbers and other characters counted in made-up text. */
static uint32_t do_text(void)
{
    static const char sample[] = "Psalm 23:1 The LORD is my shepherd; I shall not want. 3.14 x=42, "
                                 "(note) -7 words and 1,000 numbers!";
    uint32_t words = 0, numbers = 0, other = 0;
    int state = 0; /* 0 between, 1 in a word, 2 in a number */
    for (int r = 0; r < 4; r++) {
        for (const char *p = sample; *p; p++) {
            char c = (char)(*p ^ (char)(rnd() & 0)); /* keep the loop from folding away */
            int is_d = c >= '0' && c <= '9';
            int is_a = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
            switch (state) {
            case 0:
                state = is_d ? 2 : is_a ? 1 : 0;
                words += state == 1;
                numbers += state == 2;
                other += state == 0;
                break;
            case 1:
                state = is_a ? 1 : is_d ? 2 : 0;
                numbers += state == 2;
                break;
            default:
                state = (is_d || c == '.' || c == ',') ? 2 : is_a ? 1 : 0;
                words += state == 1;
                break;
            }
        }
    }
    return words * 65536u + numbers * 256u + other;
}

uint32_t bench_int(uint32_t rounds)
{
    s_seed = 1;
    uint32_t sum = 0;
    for (uint32_t r = 0; r < rounds; r++) {
        sum = sum * 31u + do_list();
        sum = sum * 31u + do_matrix();
        sum = sum * 31u + do_crc();
        sum = sum * 31u + do_text();
    }
    return sum;
}

uint32_t bench_float(uint32_t rounds)
{
    volatile double x = 1.0;
    double acc = 0.0;
    for (uint32_t r = 0; r < rounds; r++) {
        double v = x + (double)r * 0.001;
        for (int i = 1; i <= 64; i++) {
            acc += v / (double)i - v * 0.5 + (double)i * 1e-3;
            v = v * 1.0001 + 0.5;
        }
    }
    return (uint32_t)(int64_t)(acc * 1000.0);
}
