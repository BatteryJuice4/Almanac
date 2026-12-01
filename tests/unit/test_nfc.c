/* test_nfc.c — the NFC layer against the simulated field (sim/nfc_fake.c): NDEF records,
 * reading each kind of tag, writing and copying, acting as a tag for a phone, and saved
 * tags on the card. The fake tags answer with os/nfc_emu, the code the device emulates
 * with, so the reader and the emulator test each other. */
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "nfc_fake.h"
#include "os/fs.h"
#include "os/ndef.h"
#include "os/nfc_emu.h"
#include "os/nfc_file.h"
#include "os/nfc_read.h"
#include "os/nfcbeam.h"
#include "os/mifare.h"
#include "os/beam.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;

static nfc_tag_t s_a, s_b, s_c;

static void count_one(void *ctx, const char *stem)
{
    (void)stem;
    (*(int *)ctx)++;
}
static uint8_t s_msg[4096];

static int msg_uri(const char *uri)
{
    ndef_writer_t w;
    ndef_w_init(&w, s_msg, sizeof(s_msg));
    ndef_w_uri(&w, uri);
    return ndef_w_finish(&w);
}

/* The tag's first NDEF record, described. */
static const char *first(const nfc_tag_t *t)
{
    static char d[160];
    const uint8_t *m;
    uint32_t n;
    ndef_iter_t it;
    ndef_rec_t r;
    d[0] = '\0';
    if (nfc_tag_ndef(t, &m, &n)) {
        ndef_iter_init(&it, m, n);
        if (ndef_next(&it, &r)) {
            ndef_describe(&r, d, sizeof(d));
        }
    }
    return d;
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);

    /* ---- NDEF ---- */
    ndef_writer_t w;
    ndef_w_init(&w, s_msg, sizeof(s_msg));
    ndef_w_uri(&w, "https://www.example.com/a");
    ndef_w_text(&w, "en", "Hello there");
    const char *vc = "BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Ada Okafor\r\nEND:VCARD\r\n";
    ndef_w_mime(&w, "text/vcard", (const uint8_t *)vc, (uint32_t)strlen(vc));
    const uint8_t wsc[] = {0x10, 0x0e, 0x00, 0x08, 0x10, 0x45, 0x00, 0x04, 'H', 'o', 'm', 'e'};
    ndef_w_mime(&w, "application/vnd.wfa.wsc", wsc, sizeof(wsc));
    static uint8_t big[600];
    memset(big, 'x', sizeof(big));
    ndef_w_mime(&w, "application/octet-stream", big, sizeof(big)); /* a long record */
    int len = ndef_w_finish(&w);
    CHECK(len > 600);
    CHECK_EQ(s_msg[4], 0x02); /* "https://www." became prefix code 2 (after header, lengths, 'U') */
    int count = 0;
    CHECK(ndef_valid(s_msg, (uint32_t)len, &count) && count == 5);
    const char *want[] = {"Link: https://www.example.com/a", "Text: Hello there", "Contact: Ada Okafor",
                          "Wi-Fi: Home", "Data application/octet-stream (600 bytes)"};
    ndef_iter_t it;
    ndef_rec_t r;
    ndef_iter_init(&it, s_msg, (uint32_t)len);
    for (int i = 0; i < 5; i++) {
        char d[120];
        CHECK(ndef_next(&it, &r));
        ndef_describe(&r, d, sizeof(d));
        if (strcmp(d, want[i])) {
            fprintf(stderr, "record %d: \"%s\"\n", i, d);
            CHECK(0);
        }
    }
    CHECK(!ndef_next(&it, &r) && !it.err);
    CHECK(!ndef_valid(s_msg, (uint32_t)len - 1, NULL)); /* cut short */
    /* Type 2 TLVs. */
    uint8_t mem[64] = {0};
    int tl = ndef_t2_wrap(s_msg, 20, mem + 16, 48);
    CHECK_EQ(tl, 23);
    uint32_t off, n;
    CHECK(ndef_t2_find(mem, sizeof(mem), &off, &n) && off == 18 && n == 20);

    /* ---- Reading ---- */
    CHECK_EQ(nfc_read(&s_a), NFC_E_NONE); /* nothing in the field */
    len = msg_uri("https://almanac.example/tag");
    CHECK(nfc_fake_make(&s_b, "ntag215", s_msg, (uint32_t)len));
    nfc_fake_put(&s_b);
    CHECK_EQ(nfc_read(&s_a), 1);
    CHECK(s_a.kind == NFC_K_T2 && !strcmp(s_a.model, "NTAG215") && s_a.units == 135 && !s_a.partial);
    CHECK(s_a.has_version && s_a.has_sig && s_a.sig[1] == (0x5a ^ 1));
    CHECK(!memcmp(s_a.mem, s_b.mem, s_b.size)); /* every page */
    CHECK(!strcmp(first(&s_a), "Link: https://almanac.example/tag"));
    char uid[40];
    nfc_tag_uid_text(&s_a, uid, sizeof(uid));
    CHECK(!strcmp(uid, "04:A1:B2:C3:D4:E5:F6"));

    /* Type 4, with a message longer than one frame. */
    ndef_w_init(&w, s_msg, sizeof(s_msg));
    static uint8_t note[1500];
    for (int i = 0; i < (int)sizeof(note); i++) {
        note[i] = (uint8_t)('a' + i % 26);
    }
    ndef_w_mime(&w, "text/plain", note, sizeof(note));
    len = ndef_w_finish(&w);
    CHECK(nfc_fake_make(&s_b, "t4", s_msg, (uint32_t)len));
    nfc_fake_put(&s_b);
    CHECK_EQ(nfc_read(&s_a), 1);
    CHECK(s_a.kind == NFC_K_T4 && s_a.ats_len == 5 && !s_a.partial);
    const uint8_t *m;
    CHECK(nfc_tag_ndef(&s_a, &m, &n) && n == (uint32_t)len && !memcmp(m, s_msg, n));

    /* Cards that keep their data: what they are, nothing more. */
    CHECK(nfc_fake_make(&s_b, "payment", NULL, 0));
    nfc_fake_put(&s_b);
    CHECK_EQ(nfc_read(&s_a), 1);
    CHECK(s_a.kind == NFC_K_SECURE && !strcmp(s_a.model, "Payment card") && s_a.size == 0);
    CHECK(!nfc_tag_can_emulate(&s_a) && !nfc_tag_can_write(&s_a));
    CHECK(nfc_fake_make(&s_b, "classic1k", NULL, 0));
    nfc_fake_put(&s_b);
    CHECK_EQ(nfc_read(&s_a), 1);
    CHECK(s_a.kind == NFC_K_CLASSIC && !strcmp(s_a.model, "MIFARE Classic 1K") && s_a.partial);
    CHECK(nfc_fake_make(&s_b, "felica", NULL, 0));
    nfc_fake_put(&s_b);
    CHECK_EQ(nfc_read(&s_a), 1);
    CHECK(s_a.kind == NFC_K_F && s_a.id.uid_len == 8);

    /* ---- Writing ---- */
    CHECK(nfc_fake_make(&s_b, "ntag213", NULL, 0)); /* blank */
    nfc_fake_put(&s_b);
    len = msg_uri("tel:+15550100");
    CHECK_EQ(nfc_write_ndef(s_msg, (uint32_t)len), 1);
    CHECK(!strcmp(first(nfc_fake_tag()), "Link: tel:+15550100"));
    CHECK(!memcmp(nfc_fake_tag()->mem, s_b.mem, 16)); /* ID and settings pages untouched */
    ndef_w_init(&w, s_msg, sizeof(s_msg));
    ndef_w_mime(&w, "text/plain", note, 200); /* NTAG213 holds 144 bytes */
    len = ndef_w_finish(&w);
    CHECK_EQ(nfc_write_ndef(s_msg, (uint32_t)len), NFC_E_FULL);
    /* Onto a Type 4 tag. */
    CHECK(nfc_fake_make(&s_b, "t4", NULL, 0));
    nfc_fake_put(&s_b);
    len = msg_uri("https://example.org/");
    CHECK_EQ(nfc_write_ndef(s_msg, (uint32_t)len), 1);
    CHECK(!strcmp(first(nfc_fake_tag()), "Link: https://example.org/"));
    /* Payment cards are not written. */
    CHECK(nfc_fake_make(&s_b, "payment", NULL, 0));
    nfc_fake_put(&s_b);
    CHECK_EQ(nfc_write_ndef(s_msg, (uint32_t)len), NFC_E_TYPE);

    /* Copying a read tag onto a blank one: page by page (Type 2 to Type 2)... */
    len = msg_uri("https://copy.example/");
    CHECK(nfc_fake_make(&s_c, "ntag215", s_msg, (uint32_t)len));
    nfc_fake_put(&s_c);
    CHECK_EQ(nfc_read(&s_a), 1);
    CHECK(nfc_fake_make(&s_b, "ntag216", NULL, 0));
    nfc_fake_put(&s_b);
    CHECK_EQ(nfc_write_copy(&s_a), 1);
    CHECK(!strcmp(first(nfc_fake_tag()), "Link: https://copy.example/"));
    /* ...its NDEF message otherwise (Type 2 to Type 4). */
    CHECK(nfc_fake_make(&s_b, "t4", NULL, 0));
    nfc_fake_put(&s_b);
    CHECK_EQ(nfc_write_copy(&s_a), 1);
    CHECK(!strcmp(first(nfc_fake_tag()), "Link: https://copy.example/"));
    /* A bigger tag's data does not go onto a smaller one. */
    CHECK(nfc_fake_make(&s_b, "ntag213", NULL, 0));
    nfc_fake_put(&s_b);
    CHECK_EQ(nfc_write_copy(&s_a), NFC_E_FULL);
    nfc_fake_away();

    /* ---- Acting as a tag ---- */
    static nfc_emu_t emu;
    hal_nfc_target_t as;
    CHECK_EQ(nfc_fake_phone_read(&s_b), NFC_E_NONE); /* not listening */
    s_c = s_a; /* the NTAG215 read above */
    nfc_emu_init(&emu, &s_c, true);
    nfc_emu_target(&s_c, &as);
    CHECK(hal_nfc_listen(&as, nfc_emu_respond, &emu));
    CHECK_EQ(nfc_fake_phone_read(&s_b), 1);
    CHECK(s_b.kind == NFC_K_T2 && !strcmp(s_b.model, "NTAG215") && s_b.units == 135);
    CHECK(!memcmp(s_b.id.uid, s_a.id.uid, 7)); /* the same ID (in the simulator) */
    CHECK(!memcmp(s_b.mem, s_a.mem, s_a.size) && s_b.has_sig);
    /* Read-only: a phone's write is refused and the copy stays as saved. */
    len = msg_uri("https://other.example/");
    CHECK_EQ(nfc_fake_phone_write(s_msg, (uint32_t)len), NFC_E_LOCKED);
    CHECK(!emu.written && !memcmp(s_c.mem, s_a.mem, s_a.size));
    hal_nfc_off();
    /* NDEF data acted as a Type 4 tag (what beaming uses). */
    len = msg_uri("https://beam.example/");
    CHECK(nfc_emu_make_t4(&s_c, s_msg, (uint32_t)len));
    nfc_emu_init(&emu, &s_c, false);
    nfc_emu_target(&s_c, &as);
    CHECK(as.sak & 0x20);
    {
        /* A 10-byte (triple size) UID: the chip can't emulate it, so a 7-byte random ID
         * with a double-size ATQA, which the HAL takes (as the board does). */
        static nfc_tag_t tri; /* big: not on the stack */
        tri = s_c;
        tri.id.uid_len = 10;
        tri.id.atqa[0] = 0x84; /* triple size */
        hal_nfc_target_t bas;
        nfc_emu_target(&tri, &bas);
        CHECK_EQ(bas.uid_len, 7);
        CHECK_EQ(bas.uid[0], 0x08);
        CHECK_EQ(bas.atqa[0], 0x44);
        hal_nfc_target_t bad = bas;
        bad.uid_len = 10;
        CHECK(!hal_nfc_listen(&bad, nfc_emu_respond, &emu)); /* the HAL refuses it */
    }
    CHECK(hal_nfc_listen(&as, nfc_emu_respond, &emu));
    CHECK_EQ(nfc_fake_phone_read(&s_b), 1);
    CHECK(s_b.kind == NFC_K_T4 && !strcmp(first(&s_b), "Link: https://beam.example/"));
    CHECK_EQ(nfc_fake_phone_read(&s_b), 1); /* a second reader session starts over */
    CHECK(!strcmp(first(&s_b), "Link: https://beam.example/"));
    /* Writable: a phone writes new data onto the device's tag. */
    len = msg_uri("https://reply.example/");
    CHECK_EQ(nfc_fake_phone_write(s_msg, (uint32_t)len), 1);
    CHECK(emu.written && !strcmp(first(&s_c), "Link: https://reply.example/"));
    len = msg_uri("https://beam.example/"); /* (used again below) */
    CHECK(nfc_emu_make_t4(&s_c, s_msg, (uint32_t)len));
    hal_nfc_off();
    CHECK_EQ(nfc_fake_phone_read(&s_b), NFC_E_NONE);

    /* ---- Saved tags ---- */
    g_fake_rtc = 1795534200; /* 2026-11-24 15:30:00 UTC */
    char stem[NFC_NAME_MAX];
    CHECK(nfc_file_stem("  Office/door: 2? ", stem, sizeof(stem)) && !strcmp(stem, "Officedoor 2"));
    CHECK(!nfc_file_stem("///", stem, sizeof(stem)));
    s_a.partial = true; /* pretend pages 8.. were not read */
    memset(s_a.known, 0, sizeof(s_a.known));
    s_a.known[0] = 0xff;
    CHECK_EQ(nfc_file_save(&s_a, "Office door"), 0);
    CHECK(nfc_file_exists("Office door") && !strcmp(s_a.name, "Office door") && s_a.saved != 0);
    CHECK_EQ(nfc_file_load(&s_b, "Office door"), 0);
    CHECK(s_b.kind == NFC_K_T2 && !strcmp(s_b.model, "NTAG215") && s_b.units == 135 && s_b.size == 540);
    CHECK(!memcmp(s_b.mem, s_a.mem, 540) && !memcmp(&s_b.id, &s_a.id, sizeof(s_a.id)));
    CHECK(s_b.has_version && s_b.has_sig && !memcmp(s_b.sig, s_a.sig, 32));
    CHECK(s_b.partial && nfc_tag_known(&s_b, 7) && !nfc_tag_known(&s_b, 8));
    CHECK(!strcmp(s_b.name, "Office door") && s_b.saved == s_a.saved);
    static char json[4096];
    int jn = fs_read_file(NFC_DIR "/Office door.json", json, sizeof(json) - 1);
    CHECK(jn > 0);
    json[jn > 0 ? jn : 0] = '\0';
    CHECK(strstr(json, "\"ndef\": [\"Link: https://copy.example/\"]") != NULL);
    CHECK(strstr(json, "\"uid\": \"04A1B2C3D4E5F6\"") != NULL);
    /* A secure card: no .bin. */
    CHECK(nfc_fake_make(&s_c, "payment", NULL, 0));
    CHECK_EQ(nfc_file_save(&s_c, "Bank"), 0);
    CHECK(!fs_exists(NFC_DIR "/Bank.bin"));
    CHECK_EQ(nfc_file_load(&s_b, "Bank"), 0);
    CHECK(s_b.kind == NFC_K_SECURE && s_b.size == 0 && !strcmp(s_b.model, "Payment card"));
    /* A Type 4 tag. */
    CHECK(nfc_emu_make_t4(&s_c, s_msg, (uint32_t)len));
    CHECK_EQ(nfc_file_save(&s_c, "Beam"), 0);
    CHECK_EQ(nfc_file_load(&s_b, "Beam"), 0);
    CHECK(s_b.kind == NFC_K_T4 && s_b.size == s_c.size && !strcmp(first(&s_b), "Link: https://beam.example/"));
    /* Listing, a damaged file, removing. */
    int listed = 0;
    CHECK_EQ(nfc_file_list(count_one, &listed), 3);
    CHECK_EQ(listed, 3);
    CHECK_EQ(fs_write_file(NFC_DIR "/Broken.json", "{\"kind\": ", 10), 0);
    CHECK_EQ(nfc_file_load(&s_b, "Broken"), HAL_FS_EINVAL);
    CHECK_EQ(fs_write_file(NFC_DIR "/Short.json", "{\"kind\": \"T2\", \"size\": 540}", 29), 0);
    CHECK_EQ(nfc_file_load(&s_b, "Short"), HAL_FS_ENOENT); /* its .bin is missing */
    CHECK_EQ(nfc_file_remove("Office door"), 0);
    CHECK(!fs_exists(NFC_DIR "/Office door.json") && !fs_exists(NFC_DIR "/Office door.bin"));

    /* ---- Crypto-1 against the published trace (Garcia et al.) ---- */
    {
        /* Replay the published trace: key, card UID, tag nonce nt, and the reader's chosen
         * nonce nR. The enciphered {nR}{aR} on the wire is a1e458ce 6eea41e0 and the tag's
         * {aT} is 5cadf439. */
        uint8_t key[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
        uint8_t cuid[4] = {0x9c, 0x59, 0x9b, 0x32}, nt[4] = {0x82, 0xa4, 0x16, 0x6c};
        uint8_t nr[4] = {0xef, 0xea, 0x1c, 0xda}, ar[4], at[4];
        crypto1_nonce_next(nt, 64, ar);
        crypto1_nonce_next(nt, 96, at);
        crypto1_t c;
        crypto1_init(&c, key, cuid, nt);
        uint8_t enc[8]; /* enciphered {nR}{aR} */
        for (int i = 0; i < 4; i++) { /* {nR}: plaintext fed into the LFSR */
            uint8_t e = 0;
            for (int b = 0; b < 8; b++) {
                uint8_t bit = (nr[i] >> b) & 1;
                e |= (uint8_t)((bit ^ crypto1_bit(&c, bit, false)) << b);
            }
            (void)crypto1_peek(&c); /* parity: no clock */
            enc[i] = e;
        }
        for (int i = 0; i < 4; i++) { /* {aR}: pure keystream */
            uint8_t e = 0;
            for (int b = 0; b < 8; b++) {
                e |= (uint8_t)((((ar[i] >> b) & 1) ^ crypto1_bit(&c, 0, false)) << b);
            }
            enc[4 + i] = e;
        }
        CHECK(enc[0] == 0xa1 && enc[1] == 0xe4 && enc[2] == 0x58 && enc[3] == 0xce);
        CHECK(enc[4] == 0x6e && enc[5] == 0xea && enc[6] == 0x41 && enc[7] == 0xe0);
        uint8_t ate[4]; /* the tag's enciphered {aT} */
        for (int i = 0; i < 4; i++) {
            uint8_t e = 0;
            for (int b = 0; b < 8; b++) {
                e |= (uint8_t)((((at[i] >> b) & 1) ^ crypto1_bit(&c, 0, false)) << b);
            }
            ate[i] = e;
        }
        CHECK(ate[0] == 0x5c && ate[1] == 0xad && ate[2] == 0xf4 && ate[3] == 0x39);
    }
    {
        mifare_keys_t mk = {0};
        mifare_keys_default(&mk);
        CHECK(mk.count >= 8);
        uint8_t ff[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
        int before = mk.count;
        mifare_keys_add(&mk, ff); /* already there */
        CHECK(mk.count == before);
    }

    /* ---- MIFARE Classic: read with known keys end to end ---- */
    CHECK(nfc_fake_make(&s_b, "classic1k", NULL, 0));
    nfc_fake_put(&s_b);
    CHECK_EQ(nfc_read(&s_a), 1);
    CHECK(s_a.kind == NFC_K_CLASSIC && s_a.units == 64);
    {
        mifare_keys_t mk = {0};
        mifare_keys_default(&mk);
        int sectors = mifare_read(&s_a, &mk);
        CHECK(sectors == 15);  /* all but sector 5 (its key is not a default) */
        CHECK(s_a.partial);    /* sector 5 unread */
        CHECK(nfc_tag_known(&s_a, 0) && nfc_tag_known(&s_a, 4) && nfc_tag_known(&s_a, 63));
        CHECK(!nfc_tag_known(&s_a, 20) && !nfc_tag_known(&s_a, 23)); /* sector 5 = blocks 20..23 */
        CHECK(s_a.mem[16] == 0x10 && s_a.mem[17] == 0x11);          /* block 1 data read back */
        /* The working key (FFFFFFFFFFFF) shows in the sector-0 trailer's key A slot. */
        CHECK(s_a.mem[3 * 16] == 0xff && s_a.mem[3 * 16 + 5] == 0xff);
        /* Reading again with the secret key added recovers sector 5 too. */
        uint8_t secret[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
        mifare_keys_add(&mk, secret);
        nfc_fake_put(&s_b);
        CHECK_EQ(nfc_read(&s_a), 1);
        CHECK_EQ(mifare_read(&s_a, &mk), 16);
        CHECK(nfc_tag_known(&s_a, 20) && nfc_tag_known(&s_a, 23));
    }
    nfc_fake_away();

    /* ---- Beaming over NFC: the inbox and one look from the sender ---- */
    nfcbeam_inbox_t in = {.name = "Sam's PDA", .max = NFCBEAM_DIRECT_MAX, .has_bt = true,
                          .addr = {0x02, 0x50, 0x44, 0x41, 0x00, 0x01}, .addr_type = 1};
    nfcbeam_inbox_t back;
    nfcbeam_inbox_tag(&s_c, &in);
    CHECK(nfcbeam_inbox_parse(&s_c, &back) && !strcmp(back.name, "Sam's PDA") && back.max == 2048);
    CHECK(back.has_bt && back.addr[5] == 0x01 && back.addr_type == 1);
    CHECK(!nfcbeam_inbox_parse(&s_a, &back)); /* an ordinary tag */
    int blen = 0;
    CHECK(nfcbeam_received(&s_c, &blen) == NULL);
    static uint8_t bm[3000];
    int bn = beam_build(bm, sizeof(bm), BEAM_MEMO, "Lunch?", "Ray's PDA", "Lunch?\nNoon", 11);
    hal_bt_dev_t peer;
    CHECK_EQ(nfcbeam_send(bm, bn, &peer), NFCB_NONE); /* nothing held */
    nfc_fake_put(&s_c);
    CHECK_EQ(nfcbeam_send(bm, bn, &peer), NFCB_SENT);
    CHECK(!strcmp(peer.name, "Sam's PDA"));
    const uint8_t *rx = nfcbeam_received(nfc_fake_tag(), &blen);
    beam_info_t bi;
    CHECK(rx && blen == bn && beam_parse(rx, blen, &bi) && bi.kind == BEAM_MEMO && !strcmp(bi.title, "Lunch?"));
    /* Too big for NFC: handed over to Bluetooth, or refused when it has none. */
    static char long_body[2400];
    memset(long_body, 'x', sizeof(long_body));
    bn = beam_build(bm, sizeof(bm), BEAM_MEMO, "Long", "Ray's PDA", long_body, (int)sizeof(long_body));
    nfc_fake_put(&s_c);
    CHECK_EQ(nfcbeam_send(bm, bn, &peer), NFCB_HANDOVER);
    CHECK(peer.pda && peer.addr[0] == 0x02 && peer.addr_type == 1 && nfcbeam_received(nfc_fake_tag(), &blen) == NULL);
    in.has_bt = false;
    nfcbeam_inbox_tag(&s_c, &in);
    nfc_fake_put(&s_c);
    CHECK_EQ(nfcbeam_send(bm, bn, &peer), NFCB_NO_BT);
    CHECK(nfc_fake_make(&s_b, "ntag213", NULL, 0));
    nfc_fake_put(&s_b);
    CHECK_EQ(nfcbeam_send(bm, bn, &peer), NFCB_NOT_ALMANAC);
    nfc_fake_away();

    TEST_MAIN_END();
}
