/*
 * wav.c — WAV files for voice memos (wav.h).
 */
#include "os/wav.h"

#include <string.h>

#include "hal.h"
#include "os/adpcm.h"

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

static uint32_t get16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t get32(const uint8_t *p)
{
    return get16(p) | get16(p + 2) << 16;
}

/* Samples in data_len bytes of our blocks. */
static uint32_t ima_samples(uint32_t data_len, uint32_t align)
{
    uint32_t spb = (align - 4) * 2 + 1;
    return data_len / align * spb + (uint32_t)adpcm_samples((int)(data_len % align));
}

void wav_header(uint8_t h[WAV_HDR], uint32_t rate, uint32_t data_len)
{
    memset(h, 0, WAV_HDR);
    memcpy(h, "RIFF", 4);
    put32(h + 4, WAV_HDR - 8 + data_len);
    memcpy(h + 8, "WAVEfmt ", 8);
    put32(h + 16, 20);
    put16(h + 20, WAV_FMT_IMA);
    put16(h + 22, 1);
    put32(h + 24, rate);
    put32(h + 28, rate * ADPCM_BLOCK / ADPCM_SAMPLES); /* bytes a second */
    put16(h + 32, ADPCM_BLOCK);
    put16(h + 34, 4);
    put16(h + 36, 2); /* extra bytes: */
    put16(h + 38, ADPCM_SAMPLES);
    memcpy(h + 40, "fact", 4);
    put32(h + 44, 4);
    put32(h + 48, ima_samples(data_len, ADPCM_BLOCK));
    memcpy(h + 52, "data", 4);
    put32(h + 56, data_len);
}

int wav_create(const char *path, uint32_t rate)
{
    uint8_t h[WAV_HDR];
    wav_header(h, rate, 0);
    int fd = hal_fs_open(path, HAL_FS_WRITE);
    if (fd < 0) {
        return fd;
    }
    int n = hal_fs_write(fd, h, WAV_HDR);
    int rc = hal_fs_close(fd);
    return n < 0 ? n : n != WAV_HDR ? HAL_FS_EIO : rc < 0 ? rc : 0;
}

/* Rewrites the header's three sizes for a file of `size` bytes. */
static int patch(const char *path, uint32_t size)
{
    uint32_t data_len = size > WAV_HDR ? size - WAV_HDR : 0;
    uint8_t b[4];
    int fd = hal_fs_open(path, HAL_FS_WRITE | HAL_FS_UPDATE);
    if (fd < 0) {
        return fd;
    }
    int rc = 0;
    static const uint32_t at[3] = {4, 48, 56};
    uint32_t v[3] = {WAV_HDR - 8 + data_len, ima_samples(data_len, ADPCM_BLOCK), data_len};
    for (int i = 0; i < 3 && rc >= 0; i++) {
        put32(b, v[i]);
        rc = hal_fs_seek(fd, at[i]);
        if (rc >= 0) {
            rc = hal_fs_write(fd, b, 4) == 4 ? 0 : HAL_FS_EIO;
        }
    }
    int c = hal_fs_close(fd);
    return rc < 0 ? rc : c < 0 ? c : 0;
}

int wav_append(const char *path, const uint8_t *data, int len)
{
    int fd = hal_fs_open(path, HAL_FS_WRITE | HAL_FS_APPEND);
    if (fd < 0) {
        return fd;
    }
    int n = hal_fs_write(fd, data, len);
    int rc = hal_fs_close(fd);
    if (n < 0 || rc < 0) {
        return n < 0 ? n : rc;
    }
    if (n != len) {
        return HAL_FS_ENOSPC;
    }
    hal_fs_entry_t st;
    rc = hal_fs_stat(path, &st);
    return rc < 0 ? rc : patch(path, st.size);
}

int wav_repair(const char *path)
{
    hal_fs_entry_t st;
    int rc = hal_fs_stat(path, &st);
    if (rc < 0) {
        return rc;
    }
    if (st.size < WAV_HDR) {
        return HAL_FS_EINVAL;
    }
    return patch(path, st.size);
}

static bool info(const char *path, wav_info_t *out, bool stereo)
{
    memset(out, 0, sizeof(*out));
    hal_fs_entry_t st;
    if (hal_fs_stat(path, &st) < 0) {
        return false;
    }
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    uint8_t h[12];
    bool ok = hal_fs_read(fd, h, 12) == 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4);
    bool fmt = false;
    uint32_t pos = 12, fact = 0;
    /* Chunks: "fmt " and "data" are needed, "fact" is used, others (LIST...) skipped. */
    while (ok && pos + 8 <= st.size) {
        uint8_t c[8];
        if (hal_fs_seek(fd, pos) != (int32_t)pos || hal_fs_read(fd, c, 8) != 8) {
            ok = false;
            break;
        }
        uint32_t len = get32(c + 4);
        if (!memcmp(c, "fmt ", 4)) {
            uint8_t f[16];
            if (len < 16 || hal_fs_read(fd, f, 16) != 16) {
                ok = false;
                break;
            }
            out->format = (uint16_t)get16(f);
            out->channels = (uint16_t)get16(f + 2);
            out->rate = get32(f + 4);
            out->align = (uint16_t)get16(f + 12);
            out->bits = (uint16_t)get16(f + 14);
            fmt = true;
        } else if (!memcmp(c, "fact", 4) && len >= 4) {
            uint8_t f[4];
            if (hal_fs_read(fd, f, 4) == 4) {
                fact = get32(f);
            }
        } else if (!memcmp(c, "data", 4)) {
            out->data_off = pos + 8;
            uint32_t have = st.size - out->data_off;
            out->data_len = len < have ? len : have; /* a cut file: what is there */
            break;
        }
        pos += 8 + len + (len & 1); /* chunks are padded to even sizes */
    }
    hal_fs_close(fd);
    ok =
        ok && fmt && out->data_off && (out->channels == 1 || (stereo && out->channels == 2)) &&
        out->rate >= 4000 && out->rate <= 48000;
    if (ok && out->format == WAV_FMT_IMA) {
        ok = out->channels == 1 && out->bits == 4 && out->align > 4 && out->align <= 4096;
        if (ok) {
            uint32_t n = ima_samples(out->data_len, out->align);
            out->samples = fact && fact <= n ? fact : n;
        }
    } else if (ok && out->format == WAV_FMT_PCM) {
        ok = out->bits == 16 && out->align == 2 * out->channels;
        out->samples = out->data_len / out->align;
    } else {
        ok = false;
    }
    return ok;
}

bool wav_info(const char *path, wav_info_t *out)
{
    return info(path, out, false);
}

bool wav_info_music(const char *path, wav_info_t *out)
{
    return info(path, out, true);
}

uint32_t wav_ms(const wav_info_t *w)
{
    return w->rate ? (uint32_t)((uint64_t)w->samples * 1000u / w->rate) : 0;
}
