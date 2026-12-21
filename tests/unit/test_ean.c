/* test_ean.c — the camera module's product barcode reader (modules/camera/src/ean.c): codes
 * drawn here from the symbology's module patterns (written out independently of the
 * decoder's tables), at odd sizes, blurred, with ink spread, uneven light and noise; upside
 * down and upright; and pictures that must give nothing (no code, a wrong check digit, noise,
 * a code cut off). */
#include <math.h>
#include <string.h>

#include "ean.h"
#include "test.h"

#define W 320
#define H 64

static const char *k_l[10] = {"0001101", "0011001", "0010011", "0111101", "0100011",
                              "0110001", "0101111", "0111011", "0110111", "0001011"};
static const char *k_g[10] = {"0100111", "0110011", "0011011", "0100001", "0011101",
                              "0111001", "0000101", "0010001", "0001001", "0010111"};
static const char *k_par[10] = {"LLLLLL", "LLGLGG", "LLGGLG", "LLGGGL", "LGLLGG",
                                "LGGLLG", "LGGGLL", "LGLGLG", "LGLGGL", "LGGLGL"};

/* A code's modules ('1' bar), with no quiet zone. */
static int modules(const char *d, char *out)
{
    int n = (int)strlen(d), at = 0;
    strcpy(out, "101");
    at = 3;
    int half = n == 13 ? 6 : 4;
    for (int i = 0; i < half; i++) {
        int v = d[(n == 13 ? 1 : 0) + i] - '0';
        int g = n == 13 && k_par[d[0] - '0'][i] == 'G';
        memcpy(out + at, g ? k_g[v] : k_l[v], 7);
        at += 7;
    }
    memcpy(out + at, "01010", 5);
    at += 5;
    for (int i = 0; i < half; i++) {
        int v = d[(n == 13 ? 1 + half : half) + i] - '0';
        for (int b = 0; b < 7; b++) {
            out[at++] = k_l[v][b] == '1' ? '0' : '1'; /* R: L's complement */
        }
    }
    memcpy(out + at, "101", 3);
    at += 3;
    out[at] = '\0';
    return at;
}

static uint32_t s_seed = 12345;
static int noise(int amp)
{
    s_seed = s_seed * 1103515245u + 12345u;
    return amp ? (int)((s_seed >> 16) % (unsigned)(2 * amp + 1)) - amp : 0;
}

typedef struct {
    float u;      /* pixels a module */
    float x0;     /* where the code starts */
    float spread; /* ink spread: bars this many pixels wider */
    int blur;     /* box blur radius */
    int dark, light;
    int slope;    /* the light changing across the picture */
    int amp;      /* noise */
} look_t;

static uint8_t s_pic[H][W];

/* Draws the code across the picture (every row alike, then noise). */
static void draw(const char *digits, const look_t *k)
{
    char m[100];
    int n = modules(digits, m);
    float row[W];
    for (int x = 0; x < W; x++) {
        /* how much of pixel x is ink: area sampling, 8 steps */
        float ink = 0;
        for (int s = 0; s < 8; s++) {
            float p = (float)x + ((float)s + 0.5f) / 8.0f;
            float q = (p - k->x0 + k->spread / 2) / k->u;
            int on = 0;
            for (int dq = 0; dq < 2 && !on; dq++) { /* spread: a bar reaches a little further */
                float qq = dq ? (p - k->x0 - k->spread / 2) / k->u : q;
                int i = (int)floorf(qq);
                on = i >= 0 && i < n && m[i] == '1';
            }
            ink += on ? 1.0f / 8 : 0;
        }
        row[x] = ink;
    }
    float b[W];
    for (int x = 0; x < W; x++) {
        float s = 0;
        int c = 0;
        for (int d = -k->blur; d <= k->blur; d++) {
            if (x + d >= 0 && x + d < W) {
                s += row[x + d];
                c++;
            }
        }
        b[x] = s / (float)c;
    }
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            int light = k->light + k->slope * x / W;
            int v = (int)(light - b[x] * (float)(light - k->dark)) + noise(k->amp);
            s_pic[y][x] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
    }
}

static const look_t k_plain = {2.0f, 40, 0, 0, 30, 220, 0, 0};

static int find(char *out)
{
    return ean_find(&s_pic[0][0], W, H, W, out);
}

static void test_check_digit(void)
{
    CHECK(ean_check_ok("4006381333931", 13));
    CHECK(!ean_check_ok("4006381333932", 13));
    CHECK(ean_check_ok("96385074", 8));
    CHECK(ean_check_ok("0036000291452", 13)); /* UPC-A 036000291452 */
    CHECK(!ean_check_ok("40063813339", 11));
    CHECK(!ean_check_ok("40O6381333931", 13));
}

static void test_clean(void)
{
    const char *codes[] = {"4006381333931", "0036000291452", "9780201379624", "5901234123457"};
    for (int i = 0; i < 4; i++) {
        char out[14] = "";
        draw(codes[i], &k_plain);
        CHECK_EQ(find(out), EAN_13);
        CHECK(!strcmp(out, codes[i]));
    }
    char out[14] = "";
    draw("96385074", &k_plain);
    CHECK_EQ(find(out), EAN_8);
    CHECK(!strcmp(out, "96385074"));
}

/* Odd sizes, blur, ink spread, a dim and uneven picture, noise. */
static void test_hard(void)
{
    const look_t looks[] = {
        {1.6f, 30, 0, 0, 40, 200, 0, 6},       /* small */
        {2.37f, 12, 0.6f, 1, 50, 190, -40, 8}, /* fat bars, soft, light falling off */
        {3.1f, 14, -0.5f, 1, 70, 170, 30, 10}, /* thin bars, low contrast */
        {1.9f, 100, 0.3f, 0, 20, 240, 0, 14},  /* noisy */
    };
    for (unsigned i = 0; i < sizeof(looks) / sizeof(looks[0]); i++) {
        char out[14] = "";
        draw("9780201379624", &looks[i]);
        int r = find(out);
        CHECK_EQ(r, EAN_13);
        if (r != EAN_13 || strcmp(out, "9780201379624")) {
            fprintf(stderr, "  look %u read \"%s\"\n", i, out);
        }
    }
}

/* Over many sizes, blurs, spreads and noises: a code may go unread, but is never read wrong;
 * and most sharp enough pictures (a module 2 pixels or more, blur of 3 at most) are read. */
static void test_never_wrong(void)
{
    const char *codes[] = {"9780201379624", "7622210449283", "96385074"};
    int sharp = 0, sharp_read = 0;
    for (int c = 0; c < 3; c++) {
        for (float u = 1.5f; u < 3.6f; u += 0.13f) {
            for (int blur = 0; blur <= 2; blur++) {
                for (int amp = 0; amp <= 16; amp += 8) {
                    for (int sp = -1; sp <= 1; sp++) {
                        look_t k = {u, 14, (float)sp * 0.4f, blur, 40 + amp, 210 - amp, sp * 30, amp};
                        if (k.x0 + 95 * u > W - 3 * u) {
                            continue;
                        }
                        char out[14] = "";
                        draw(codes[c], &k);
                        int r = find(out);
                        if (r && strcmp(out, codes[c])) {
                            fprintf(stderr, "  %s read as %s (u %.2f, blur %d, noise %d, spread %d)\n", codes[c],
                                    out, u, blur, amp, sp);
                            CHECK(0);
                        }
                        if (u >= 2.0f && blur <= 1) {
                            sharp++;
                            sharp_read += r != 0;
                        }
                    }
                }
            }
        }
    }
    CHECK(sharp_read * 10 >= sharp * 8); /* 80 % or more */
    printf("sharp pictures read: %d of %d\n", sharp_read, sharp);
}

/* Turned half round (read right to left) and upright (down the columns). */
static void test_turned(void)
{
    char out[14] = "";
    draw("4006381333931", &k_plain);
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W / 2; x++) {
            uint8_t t = s_pic[y][x];
            s_pic[y][x] = s_pic[y][W - 1 - x];
            s_pic[y][W - 1 - x] = t;
        }
    }
    CHECK_EQ(find(out), EAN_13);
    CHECK(!strcmp(out, "4006381333931"));
    /* upright: the same picture's rows as columns of a tall one */
    static uint8_t tall[W][H];
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            tall[x][y] = s_pic[y][x];
        }
    }
    memset(out, 0, sizeof(out));
    CHECK_EQ(ean_find(&tall[0][0], H, W, H, out), EAN_13);
    CHECK(!strcmp(out, "4006381333931"));
}

/* Nothing to read: no code, a wrong check digit, noise, a cut-off code. */
static void test_nothing(void)
{
    char out[14] = "";
    memset(s_pic, 200, sizeof(s_pic));
    CHECK_EQ(find(out), EAN_NONE);
    /* a code whose check digit is wrong: drawn from modules anyway */
    draw("4006381333932", &k_plain);
    CHECK_EQ(find(out), EAN_NONE);
    for (int t = 0; t < 20; t++) { /* random stripes and noise */
        for (int x = 0; x < W; x++) {
            int v = noise(1) > 0 ? 30 : 220;
            int wdt = 1 + (noise(3) + 3);
            for (int k = 0; k < wdt && x < W; k++, x++) {
                for (int y = 0; y < H; y++) {
                    s_pic[y][x] = (uint8_t)(v + noise(10));
                }
            }
        }
        CHECK_EQ(find(out), EAN_NONE);
    }
    look_t cut = k_plain;
    cut.x0 = -60; /* its start off the picture */
    draw("4006381333931", &cut);
    CHECK_EQ(find(out), EAN_NONE);
    /* a line too short or too long */
    CHECK_EQ(ean_line(&s_pic[0][0], 10, out), EAN_NONE);
    CHECK_EQ(ean_line(&s_pic[0][0], EAN_LINE_MAX + 1, out), EAN_NONE);
}

int main(void)
{
    test_check_digit();
    test_clean();
    test_hard();
    test_never_wrong();
    test_turned();
    test_nothing();
    TEST_MAIN_END();
}
