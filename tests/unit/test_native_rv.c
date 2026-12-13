/* test_native_rv.c — a native app's RISC-V code, loaded by the system's own loader and run:
 * tests/native/README.md. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os/native_bin.h"
#include "rv32.h"
#include "test.h"

#define MEM   (256u * 1024u) /* the app's memory: image, then its heap, then its stack */
#define TRAP  0xE0000000u    /* the table's functions "are" here, 4 bytes apart */
#define BACK  0xF0000000u    /* where the system's call returns to */
#define SLOTS ((sizeof(pda_api_table_t) - offsetof(pda_api_table_t, api_version)) / sizeof(void *))
#define SLOT(f) ((offsetof(pda_api_table_t, f) - offsetof(pda_api_table_t, api_version)) / sizeof(void *))

static char s_title[80];
static uint32_t s_rect[6], s_heap;
static int s_freed;
static bool s_any;    /* any app (main): functions the test doesn't play return 0 */
static int s_calls;

static const char *text(rv_t *c, uint32_t a)
{
    for (uint32_t i = a;; i++) { /* ends inside its memory? */
        if (!*rv_at(c, i, 1) || c->bad) {
            return (const char *)rv_at(c, a, 1);
        }
    }
}

/* Calls code at `fn` as the system would, playing the system when it calls back. */
static uint32_t call(rv_t *c, uint32_t fn, uint32_t arg)
{
    c->pc = fn;
    c->x[1] = BACK;
    c->x[10] = arg;
    for (;;) {
        rv_run(c, 1000000);
        if (c->bad || c->pc == BACK) {
            return c->x[10];
        }
        uint32_t slot = (c->pc - TRAP) / 4u;
        uint32_t *a = &c->x[10], ret = 0;
        if (slot >= SLOTS) {
            c->bad = "jumped to nowhere";
        } else if (slot == SLOT(title)) {
            snprintf(s_title, sizeof(s_title), "%s", text(c, a[0]));
        } else if (slot == SLOT(round_rect)) {
            memcpy(s_rect, a, sizeof(s_rect));
        } else if (slot == SLOT(malloc)) {
            ret = s_heap;
            s_heap += (a[0] + 15u) & ~15u;
        } else if (slot == SLOT(free)) {
            s_freed++;
        } else if (s_any && slot == SLOT(screen)) {
            pda_screen_t scr = {.width = 240, .height = 240};
            memcpy(rv_at(c, a[0], sizeof(scr)), &scr, sizeof(scr));
        } else if (s_any && slot == SLOT(api_version)) {
            ret = PDA_API_VERSION;
        } else if (s_any && slot == SLOT(api_revision)) {
            ret = PDA_API_REVISION;
        } else if (s_any) {
            ret = slot == SLOT(file_read) ? (uint32_t)PDA_E_NOENT : 0;
        } else {
            printf("function %u\n", (unsigned)slot);
            c->bad = "called a function the test doesn't have";
        }
        s_calls++;
        for (int i = 11; i < 18; i++) {
            c->x[i] = 0xBAD00000u; /* what a call may change, it changes */
        }
        c->x[5] = c->x[6] = c->x[7] = 0xBAD00001u;
        c->x[10] = ret;
        c->pc = c->x[1];
    }
}

static uint32_t word(rv_t *c, uint32_t a) { return rv_load(c, a, 4); }

static void run(const char *file, uint32_t base, bool lui)
{
    FILE *f = fopen(file, "rb");
    CHECK(f != NULL);
    if (!f) {
        return;
    }
    static uint8_t mem[MEM];
    memset(mem, 0xA5, sizeof(mem)); /* junk: only what the loader zeroes is zero */
    pda_bin_header_t h;
    char err[120] = "";
    CHECK_EQ(fread(&h, 1, sizeof(h), f), sizeof(h));
    size_t body = fread(mem, 1, sizeof(mem), f);
    fclose(f);
    CHECK(native_bin_check(&h, (uint32_t)(sizeof(h) + body), err, sizeof(err)));
    CHECK_EQ(h.machine, PDA_MACHINE_RISCV32);
    CHECK_EQ(h.format, PDA_BIN_FORMAT_MACHINE);
    CHECK(s_any || (h.flags & PDA_BIN_F_ALIGN_4K) == (lui ? PDA_BIN_F_ALIGN_4K : 0));
    if (!native_bin_place(&h, mem, base, err, sizeof(err))) {
        fprintf(stderr, "%s at %08x: %s\n", file, (unsigned)base, err);
        CHECK(false);
        return;
    }
    rv_t c = {.mem = mem, .base = base, .size = MEM};
    uint32_t end = (native_bin_mem_size(&h) + 15u) & ~15u;
    uint32_t table = base + end; /* the system's table, with 32-bit pointers */
    rv_store(&c, table, (uint32_t)(16 + 4 * SLOTS), 4);
    rv_store(&c, table + 4, PDA_API_VERSION, 4);
    rv_store(&c, table + 8, PDA_API_REVISION, 4);
    rv_store(&c, table + 12, (uint32_t)SLOTS, 4);
    for (uint32_t i = 0; i < SLOTS; i++) {
        rv_store(&c, table + 16 + 4 * i, TRAP + 4 * i, 4);
    }
    s_heap = table + (uint32_t)(16 + 4 * SLOTS + 15u) / 16u * 16u;
    s_freed = 0;
    c.x[2] = base + MEM;       /* the stack */
    c.x[3] = c.x[4] = 0xBAD00003u; /* gp and tp are the system's: the app must not use them */

    uint32_t app = call(&c, base + h.entry, table);
    CHECK_EQ(word(&c, app), PDA_API_VERSION);
    if (s_any) {
        s_calls = 0;
        call(&c, word(&c, app + 4), 0);
        call(&c, word(&c, app + 12), 0);
        printf("%s: starts and stops: \"%s\", %d calls, %u instructions\n", file, s_title, s_calls,
               (unsigned)c.steps);
        CHECK(s_title[0]);
        if (c.bad) {
            fprintf(stderr, "%s: %s (pc %08x)\n", file, c.bad, (unsigned)(c.pc - base));
            CHECK(false);
        }
        return;
    }
    call(&c, word(&c, app + 4), 0);
    CHECK(!strcmp(s_title, "Probe five 3 518520 0deadbee"));
    CHECK_EQ(s_freed, 1);
    for (int i = 0; i < 5; i++) {
        CHECK_EQ(s_rect[i], i + 1);
    }
    CHECK_EQ(s_rect[5], PDA_ROLE_TEXT);
    pda_event_t e = {.type = PDA_EVT_PEN_DOWN, .x = 10, .y = 63};
    uint32_t at = s_heap;
    memcpy(rv_at(&c, at, sizeof(e)), &e, sizeof(e));
    call(&c, word(&c, app + 8), at);
    CHECK(!strcmp(s_title, "four at 10,63: 10, -5"));
    call(&c, word(&c, app + 8), at);
    CHECK(!strcmp(s_title, "four at 10,63: 20, -5"));
    call(&c, word(&c, app + 12), 0);
    CHECK(!strcmp(s_title, "bye"));
    CHECK_EQ(c.x[2], base + MEM); /* the stack is as it was */
    if (c.bad) {
        fprintf(stderr, "%s at %08x: %s (pc %08x, \"%s\")\n", file, (unsigned)base, c.bad,
                (unsigned)(c.pc - base), s_title);
        CHECK(false);
    }
}

int main(int argc, char **argv)
{
    if (argc == 2 && strstr(argv[1], ".riscv32.bin")) { /* does any app's code start and stop? */
        s_any = true;
        run(argv[1], 0x48000000u, true);
        run(argv[1], 0x3C7FF000u, true);
        TEST_MAIN_END();
    }
    const char *plain = PDA_TEST_ROOT "/tests/native/probe.riscv32.bin";
    const char *lui = PDA_TEST_ROOT "/tests/native/probe-lui.riscv32.bin";
    run(plain, 0x48000000u, false);
    run(plain, 0x3C0A1238u, false); /* any multiple of 8 */
    run(lui, 0x48000000u, true);
    run(lui, 0x3C7FF000u, true); /* any multiple of 4 KB */

    char name[32];
    CHECK(native_bin_file("app.bin", PDA_MACHINE_ARMV8M, name, sizeof(name)));
    CHECK(!strcmp(name, "app.bin"));
    CHECK(native_bin_file("my-tool.bin", PDA_MACHINE_RISCV32, name, sizeof(name)));
    CHECK(!strcmp(name, "my-tool.riscv32.bin"));
    CHECK(!native_bin_file("app.bin", -1, name, sizeof(name)));
    CHECK(!native_bin_file("app.bin", PDA_MACHINE_RISCV32, name, 10));
    CHECK_EQ(native_bin_machine(), -1); /* the PC runs app.so */
    TEST_MAIN_END();
}
