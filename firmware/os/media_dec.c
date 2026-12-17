/*
 * media_dec.c — MP3, Opus and WAV files decoded for the music player (media_dec.h).
 */
#include "os/media_dec.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "hal.h"
#include "os/adpcm.h"
#include "os/wav.h"

#if __has_include("minimp3.h")
#define PDA_HAS_MP3 1
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wcast-align"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#include "minimp3.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#else
#define PDA_HAS_MP3 0
#endif

#if defined(PDA_HAS_OPUS) && PDA_HAS_OPUS
#include "opus.h"
#else
#undef PDA_HAS_OPUS
#define PDA_HAS_OPUS 0
#endif

#define IN_MAX    (16 * 1024) /* MP3 bytes read ahead */
#define PCM_MAX   (5760 * 2)  /* samples of one decoded piece: Opus's 120 ms in stereo */
#define PKT_MAX   (16 * 1024) /* an Opus packet (a longer one is skipped) */
#define OPUS_RATE 48000
#define PREROLL   3840 /* Opus samples decoded before a place sought (80 ms) */

struct media_dec {
    int format;
    int fd;
    uint32_t size; /* of the file */
    uint32_t rate;
    uint64_t pos;   /* frames given out (at `rate`) */
    uint64_t total; /* frames in the file, 0 if not known */
    int16_t pcm[PCM_MAX];
    int pcm_n, pcm_at, channels; /* frames decoded and waiting */
    bool eof, bad;
    union {
        struct {
            uint32_t start, end; /* the frames' bytes, after ID3v2 and before ID3v1 */
            uint32_t bytes;      /* the Xing header's, 0 if none */
            uint8_t toc[100];
            bool has_toc;
            unsigned kbps;
            uint8_t in[IN_MAX];
            int in_n, in_at;
            uint32_t file_at; /* where the next read starts */
#if PDA_HAS_MP3
            mp3dec_t dec;
#endif
        } mp3;
        struct {
            uint32_t data;    /* the first page after the two header packets */
            uint32_t page_at; /* where the next page's header is */
            uint8_t lace[255];
            int nseg, seg;     /* this page's segments, and the next one to read */
            uint32_t seg_at;   /* the file offset of segment `seg`'s bytes */
            int64_t granule;   /* this page's */
            bool cont_skip;    /* drop a packet carried over from before a seek */
            bool synced;       /* the position is known (false just after a seek) */
            uint64_t skip_to;  /* after a seek: frames thrown away before this one */
            uint64_t dpos;     /* frames decoded from the start, with the pre-skip */
            uint32_t preskip;
            uint8_t pkt[PKT_MAX];
            void *dec; /* OpusDecoder, after this struct */
        } opus;
        struct {
            wav_info_t w;
            uint8_t io[4096];
        } wav;
    } u;
};

static uint32_t get32le(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t get32be(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | (uint32_t)p[3];
}

static int64_t get64le(const uint8_t *p)
{
    return (int64_t)((uint64_t)get32le(p) | (uint64_t)get32le(p + 4) << 32);
}

static int read_at(int fd, uint32_t at, void *buf, int len)
{
    if (hal_fs_seek(fd, at) != (int32_t)at) {
        return -1;
    }
    return hal_fs_read(fd, buf, len);
}

static uint32_t id3v2_size(const uint8_t h[10])
{
    if (memcmp(h, "ID3", 3) != 0 || (h[6] | h[7] | h[8] | h[9]) & 0x80) {
        return 0;
    }
    uint32_t n = (uint32_t)h[6] << 21 | (uint32_t)h[7] << 14 | (uint32_t)h[8] << 7 | h[9];
    return 10 + n + (h[5] & 0x10 ? 10 : 0); /* a footer */
}

static bool ends_with(const char *path, const char *ext)
{
    size_t n = strlen(path), e = strlen(ext);
    if (n < e) {
        return false;
    }
    for (size_t i = 0; i < e; i++) {
        char c = path[n - e + i];
        c = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
        if (c != ext[i]) {
            return false;
        }
    }
    return true;
}

int media_format(const char *path)
{
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return MEDIA_FMT_NONE;
    }
    uint8_t h[40];
    int n = hal_fs_read(fd, h, sizeof(h));
    hal_fs_close(fd);
    if (n >= 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) {
        return MEDIA_FMT_WAV;
    }
    if (n >= 36 && !memcmp(h, "OggS", 4) && !memcmp(h + 28, "OpusHead", 8)) {
        return MEDIA_FMT_OPUS;
    }
    if (n >= 10 && !memcmp(h, "ID3", 3)) {
        return MEDIA_FMT_MP3;
    }
    if (n >= 2 && h[0] == 0xFF && (h[1] & 0xE0) == 0xE0) {
        return MEDIA_FMT_MP3;
    }
    return ends_with(path, ".mp3") ? MEDIA_FMT_MP3 : MEDIA_FMT_NONE;
}

bool media_format_ok(int format)
{
    return format == MEDIA_FMT_WAV || (format == MEDIA_FMT_MP3 && PDA_HAS_MP3) ||
           (format == MEDIA_FMT_OPUS && PDA_HAS_OPUS);
}

static uint8_t *s_scratch;
static int s_scratch_n;

void media_dec_scratch(void *buf, int size)
{
    s_scratch = buf;
    s_scratch_n = size;
}

size_t media_dec_size(void)
{
    size_t n = (sizeof(media_dec_t) + 7u) & ~(size_t)7u;
#if PDA_HAS_OPUS
    n += (size_t)opus_decoder_get_size(2);
#endif
    return n;
}

/* ---- MP3 --------------------------------------------------------------------------------- */

#if PDA_HAS_MP3
/* The first frame's header at or after `from`: its offset, or 0. */
static uint32_t mp3_first_frame(int fd, uint32_t from, uint32_t end, uint8_t *buf, int cap)
{
    int n = read_at(fd, from, buf, cap);
    for (int i = 0; i + 4 <= n; i++) {
        if (hdr_valid(buf + i)) {
            int len = hdr_frame_bytes(buf + i, 0) + hdr_padding(buf + i);
            /* the next header follows where this one says (else a false sync) */
            if (len > 0 && i + len + 4 <= n && hdr_valid(buf + i + len) &&
                hdr_compare(buf + i, buf + i + len)) {
                return from + (uint32_t)i < end ? from + (uint32_t)i : 0;
            }
            if (len > 0 && i + len + 4 > n) {
                return from + (uint32_t)i; /* a file of one frame */
            }
        }
    }
    return 0;
}

/* Reads the frames' range, the Xing/Info header and the length. */
static bool mp3_scan(int fd, uint32_t size, uint8_t *buf, int cap, uint32_t *start, uint32_t *end,
                     uint64_t *frames, uint32_t *rate, unsigned *kbps, uint8_t toc[100],
                     bool *has_toc, uint32_t *xbytes)
{
    uint8_t h[10];
    *start = 0;
    *end = size;
    if (read_at(fd, 0, h, 10) == 10) {
        *start = id3v2_size(h);
    }
    if (size >= 128 && read_at(fd, size - 128, h, 3) == 3 && !memcmp(h, "TAG", 3)) {
        *end = size - 128;
    }
    uint32_t f = mp3_first_frame(fd, *start, *end, buf, cap);
    if (!f && *start == 0) {
        return false;
    }
    if (!f) {
        f = mp3_first_frame(fd, 0, *end, buf, cap); /* a wrong ID3 size */
        if (!f) {
            return false;
        }
    }
    *start = f;
    int n = read_at(fd, f, buf, cap < 256 ? cap : 256);
    if (n < 4 || !hdr_valid(buf)) {
        return false;
    }
    *rate = hdr_sample_rate_hz(buf);
    *kbps = hdr_bitrate_kbps(buf);
    unsigned spf = hdr_frame_samples(buf);
    *frames = 0;
    *has_toc = false;
    *xbytes = 0;
    /* Xing / Info after the side information */
    int side = HDR_TEST_MPEG1(buf) ? (HDR_IS_MONO(buf) ? 17 : 32) : (HDR_IS_MONO(buf) ? 9 : 17);
    const uint8_t *x = buf + 4 + side;
    if (n >= 4 + side + 120 && (!memcmp(x, "Xing", 4) || !memcmp(x, "Info", 4))) {
        uint32_t flags = get32be(x + 4);
        const uint8_t *p = x + 8;
        if (flags & 1) {
            *frames = (uint64_t)get32be(p) * spf;
            p += 4;
        }
        if (flags & 2) {
            *xbytes = get32be(p);
            p += 4;
        }
        if (flags & 4) {
            memcpy(toc, p, 100);
            *has_toc = true;
        }
        int len = hdr_frame_bytes(buf, 0) + hdr_padding(buf);
        if (len > 0) {
            *start = f + (uint32_t)len; /* the Xing frame is silence */
        }
    }
    if (!*frames && *kbps) { /* constant bit rate: from the size */
        *frames = (uint64_t)(*end - *start) * 8u * *rate / (*kbps * 1000u);
    }
    return *rate > 0;
}

static bool mp3_open(media_dec_t *d)
{
    uint32_t rate = 0;
    if (!mp3_scan(d->fd, d->size, d->u.mp3.in, IN_MAX, &d->u.mp3.start, &d->u.mp3.end, &d->total,
                  &rate, &d->u.mp3.kbps, d->u.mp3.toc, &d->u.mp3.has_toc, &d->u.mp3.bytes)) {
        return false;
    }
    d->rate = rate;
    mp3dec_init(&d->u.mp3.dec);
    d->u.mp3.file_at = d->u.mp3.start;
    d->u.mp3.in_n = d->u.mp3.in_at = 0;
    return true;
}

static void mp3_fill(media_dec_t *d)
{
    int left = d->u.mp3.in_n - d->u.mp3.in_at;
    memmove(d->u.mp3.in, d->u.mp3.in + d->u.mp3.in_at, (size_t)left);
    d->u.mp3.in_n = left;
    d->u.mp3.in_at = 0;
    uint32_t room = (uint32_t)(IN_MAX - left);
    uint32_t avail = d->u.mp3.end > d->u.mp3.file_at ? d->u.mp3.end - d->u.mp3.file_at : 0;
    if (room > avail) {
        room = avail;
    }
    if (room > 0) {
        int got = read_at(d->fd, d->u.mp3.file_at, d->u.mp3.in + left, (int)room);
        if (got > 0) {
            d->u.mp3.in_n += got;
            d->u.mp3.file_at += (uint32_t)got;
        }
    }
}

/* Decodes the next frame into pcm; false at the end. */
static bool mp3_next(media_dec_t *d)
{
    for (int tries = 0; tries < 64; tries++) {
        if (d->u.mp3.in_n - d->u.mp3.in_at < 2048 && d->u.mp3.file_at < d->u.mp3.end) {
            mp3_fill(d);
        }
        int have = d->u.mp3.in_n - d->u.mp3.in_at;
        if (have <= 0) {
            return false;
        }
        mp3dec_frame_info_t fi;
        int k = mp3dec_decode_frame(&d->u.mp3.dec, d->u.mp3.in + d->u.mp3.in_at, have, d->pcm, &fi);
        if (fi.frame_bytes == 0) {
            if (d->u.mp3.file_at >= d->u.mp3.end) {
                return false; /* what is left is not a frame */
            }
            d->u.mp3.in_at = d->u.mp3.in_n; /* junk: read on */
            continue;
        }
        d->u.mp3.in_at += fi.frame_bytes;
        if (k > 0) {
            d->channels = fi.channels;
            d->pcm_n = k;
            d->pcm_at = 0;
            return true;
        }
    }
    d->bad = true;
    return false;
}

static bool mp3_seek(media_dec_t *d, uint64_t frame)
{
    uint32_t span = d->u.mp3.end - d->u.mp3.start, at;
    if (d->total && d->u.mp3.has_toc) {
        double pct = (double)frame * 100.0 / (double)d->total;
        int i = pct >= 99.0 ? 99 : (int)pct;
        double a = d->u.mp3.toc[i], b = i < 99 ? d->u.mp3.toc[i + 1] : 256.0;
        double f = a + (b - a) * (pct - i);
        uint32_t bytes = d->u.mp3.bytes ? d->u.mp3.bytes : span;
        at = d->u.mp3.start + (uint32_t)(f * bytes / 256.0);
    } else if (d->total) {
        at = d->u.mp3.start + (uint32_t)((double)frame * span / (double)d->total);
    } else {
        at = d->u.mp3.start;
        frame = 0;
    }
    if (at >= d->u.mp3.end) {
        at = d->u.mp3.end;
    }
    mp3dec_init(&d->u.mp3.dec);
    d->u.mp3.file_at = at;
    d->u.mp3.in_n = d->u.mp3.in_at = 0;
    d->pos = frame;
    return true;
}
#endif

/* ---- Opus in Ogg -------------------------------------------------------------------------- */

#if PDA_HAS_OPUS
/* Reads the page header at `at`. False if there is none. */
static bool ogg_page(media_dec_t *d, uint32_t at)
{
    uint8_t h[27];
    if (read_at(d->fd, at, h, 27) != 27 || memcmp(h, "OggS", 4) != 0) {
        return false;
    }
    int nseg = h[26];
    if (read_at(d->fd, at + 27, d->u.opus.lace, nseg) != nseg) {
        return false;
    }
    uint32_t body = 0;
    for (int i = 0; i < nseg; i++) {
        body += d->u.opus.lace[i];
    }
    d->u.opus.nseg = nseg;
    d->u.opus.seg = 0;
    d->u.opus.seg_at = at + 27 + (uint32_t)nseg;
    d->u.opus.page_at = d->u.opus.seg_at + body;
    d->u.opus.granule = get64le(h + 6);
    d->u.opus.cont_skip = d->u.opus.cont_skip && (h[5] & 1); /* a continued packet first */
    return true;
}

/* The next packet into pkt; its length, 0 at the end, -1 if it was too long (skipped).
 * *page_end: it ended its page (the page's granule is then where it ends). */
static int ogg_packet(media_dec_t *d, bool *page_end)
{
    int len = 0;
    bool over = false;
    for (;;) {
        if (d->u.opus.seg >= d->u.opus.nseg) {
            if (!ogg_page(d, d->u.opus.page_at)) {
                return 0;
            }
            continue;
        }
        int l = d->u.opus.lace[d->u.opus.seg++];
        if (len + l <= PKT_MAX && !over) {
            if (l && read_at(d->fd, d->u.opus.seg_at, d->u.opus.pkt + len, l) != l) {
                return 0;
            }
            len += l;
        } else {
            over = true;
        }
        d->u.opus.seg_at += (uint32_t)l;
        if (l < 255) { /* the packet ends here */
            *page_end = d->u.opus.seg >= d->u.opus.nseg;
            if (d->u.opus.cont_skip) {
                d->u.opus.cont_skip = false;
                len = 0;
                over = false;
                continue;
            }
            return over ? -1 : len;
        }
    }
}

/* The last page's granule (the length), searching back from the end. */
static int64_t ogg_last_granule(media_dec_t *d)
{
    uint8_t *b = (uint8_t *)d->pcm; /* scratch */
    const int chunk = 4096;
    uint32_t end = d->size;
    for (int k = 0; k < 32 && end > 0; k++) {
        uint32_t from = end > (uint32_t)chunk ? end - (uint32_t)chunk : 0;
        int n = read_at(d->fd, from, b, (int)(end - from) + (end < d->size ? 3 : 0));
        for (int i = n - 27; i >= 0; i--) {
            if (!memcmp(b + i, "OggS", 4) && from + (uint32_t)i + 27 <= d->size) {
                uint8_t h[27];
                if (read_at(d->fd, from + (uint32_t)i, h, 27) == 27) {
                    int64_t g = get64le(h + 6);
                    if (g >= 0) {
                        return g;
                    }
                }
            }
        }
        end = from;
    }
    return 0;
}

static bool opus_open(media_dec_t *d)
{
    d->u.opus.cont_skip = false;
    if (!ogg_page(d, 0)) {
        return false;
    }
    bool pe;
    int n = ogg_packet(d, &pe);
    if (n < 19 || memcmp(d->u.opus.pkt, "OpusHead", 8) != 0 || d->u.opus.pkt[9] == 0 ||
        d->u.opus.pkt[9] > 2 || d->u.opus.pkt[18] != 0) {
        return false; /* only one or two channels (mapping family 0) */
    }
    d->u.opus.preskip = (uint32_t)(d->u.opus.pkt[10] | d->u.opus.pkt[11] << 8);
    n = ogg_packet(d, &pe); /* OpusTags */
    if (n == 0) {
        return false;
    }
    /* the audio starts with the next page (the tags end their page) */
    while (d->u.opus.seg < d->u.opus.nseg) {
        n = ogg_packet(d, &pe);
        if (n == 0) {
            return false;
        }
    }
    d->u.opus.data = d->u.opus.page_at;
    d->u.opus.dec = (uint8_t *)d + ((sizeof(media_dec_t) + 7u) & ~(size_t)7u);
    if (opus_decoder_init((OpusDecoder *)d->u.opus.dec, OPUS_RATE, 2) != OPUS_OK) {
        return false;
    }
    d->rate = OPUS_RATE;
    int64_t g = ogg_last_granule(d);
    d->total = g > (int64_t)d->u.opus.preskip ? (uint64_t)g - d->u.opus.preskip : 0;
    d->u.opus.synced = true;
    d->u.opus.skip_to = d->u.opus.preskip; /* frames counted with the pre-skip, until it is gone */
    d->pos = d->u.opus.dpos = 0;
    d->u.opus.seg = d->u.opus.nseg; /* the next read starts at `data` */
    d->u.opus.page_at = d->u.opus.data;
    return true;
}

/* d->pos counts frames from the stream's start including the pre-skip while decoding, and
 * media_dec_pos_ms takes it off. */
static bool opus_next(media_dec_t *d)
{
    for (;;) {
        bool page_end = false;
        int n = ogg_packet(d, &page_end);
        if (n == 0) {
            return false;
        }
        int k = n < 0 ? 0 : opus_decode((OpusDecoder *)d->u.opus.dec, d->u.opus.pkt, n, d->pcm, 5760, 0);
        if (k < 0) {
            continue; /* a damaged packet: go on */
        }
        uint64_t start = d->u.opus.dpos;
        d->u.opus.dpos += (uint64_t)k;
        if (page_end && d->u.opus.granule >= 0) {
            if (!d->u.opus.synced) {
                d->u.opus.synced = true;
                d->u.opus.dpos = (uint64_t)d->u.opus.granule;
                continue; /* the samples before were only warming the decoder */
            }
            /* the last page may end early: trim */
            if ((uint64_t)d->u.opus.granule < d->u.opus.dpos) {
                uint64_t cut = d->u.opus.dpos - (uint64_t)d->u.opus.granule;
                k = cut >= (uint64_t)k ? 0 : k - (int)cut;
                d->u.opus.dpos = (uint64_t)d->u.opus.granule;
            }
        }
        if (!d->u.opus.synced || k == 0) {
            continue;
        }
        int from = 0;
        if (start < d->u.opus.skip_to) {
            uint64_t drop = d->u.opus.skip_to - start;
            from = drop >= (uint64_t)k ? k : (int)drop;
        }
        if (from >= k) {
            continue;
        }
        d->channels = 2;
        d->pcm_at = from;
        d->pcm_n = k;
        d->pos = d->u.opus.dpos;
        return true;
    }
}

static bool opus_seek(media_dec_t *d, uint64_t frame)
{
    uint64_t want = frame + d->u.opus.preskip;
    uint64_t aim = want > PREROLL ? want - PREROLL : 0;
    uint32_t lo = d->u.opus.data, hi = d->size;
    uint8_t *b = (uint8_t *)d->pcm;
    while (aim > 0 && hi - lo > 8192) {
        uint32_t mid = lo + (hi - lo) / 2;
        int n = read_at(d->fd, mid, b, 8192);
        int i = 0;
        while (i + 27 <= n && memcmp(b + i, "OggS", 4) != 0) {
            i++;
        }
        if (i + 27 > n) {
            hi = mid;
            continue;
        }
        int64_t g = get64le(b + i + 6);
        if (g >= 0 && (uint64_t)g < aim) {
            lo = mid + (uint32_t)i;
        } else {
            hi = mid;
        }
    }
    /* `lo` is a page that ends before the aim (or the start) */
    opus_decoder_ctl((OpusDecoder *)d->u.opus.dec, OPUS_RESET_STATE);
    d->u.opus.page_at = lo;
    d->u.opus.seg = d->u.opus.nseg = 0;
    d->u.opus.cont_skip = lo != d->u.opus.data;
    d->u.opus.synced = lo == d->u.opus.data;
    d->u.opus.skip_to = want;
    d->u.opus.dpos = 0;
    d->pos = want; /* what media_dec_pos_ms says until the decoding gets there */
    d->pcm_n = d->pcm_at = 0;
    return true;
}
#endif

/* ---- WAV --------------------------------------------------------------------------------- */

static bool wav_next(media_dec_t *d)
{
    wav_info_t *w = &d->u.wav.w;
    if (d->pos >= w->samples) {
        return false;
    }
    if (w->format == WAV_FMT_PCM) {
        uint32_t want = (uint32_t)(PCM_MAX / 2);
        uint64_t left = w->samples - d->pos;
        if (want > left) {
            want = (uint32_t)left;
        }
        uint32_t bytes = want * w->align;
        if (bytes > sizeof(d->u.wav.io)) {
            bytes = (uint32_t)sizeof(d->u.wav.io) / w->align * w->align;
        }
        int got = read_at(d->fd, w->data_off + (uint32_t)d->pos * w->align, d->u.wav.io, (int)bytes);
        int frames = got > 0 ? got / w->align : 0;
        if (frames <= 0) {
            return false;
        }
        for (int i = 0; i < frames * w->channels; i++) {
            d->pcm[i] = (int16_t)(d->u.wav.io[2 * i] | d->u.wav.io[2 * i + 1] << 8);
        }
        d->channels = w->channels;
        d->pcm_n = frames;
        d->pcm_at = 0;
        return true;
    }
    uint32_t spb = (uint32_t)(w->align - 4) * 2 + 1;
    uint32_t b = (uint32_t)(d->pos / spb);
    uint32_t off = b * w->align;
    if (off >= w->data_len || w->align > sizeof(d->u.wav.io)) {
        return false;
    }
    uint32_t len = w->data_len - off < w->align ? w->data_len - off : w->align;
    int got = read_at(d->fd, w->data_off + off, d->u.wav.io, (int)len);
    if (got < 4 || d->u.wav.io[2] > 88) {
        return false;
    }
    int n = adpcm_decode_n(d->u.wav.io, got, d->pcm, PCM_MAX);
    if (n <= 0) {
        return false;
    }
    d->channels = 1;
    d->pcm_n = n;
    d->pcm_at = (int)(d->pos - (uint64_t)b * spb);
    return d->pcm_at < n;
}

/* ---- The decoder --------------------------------------------------------------------------- */

media_dec_t *media_dec_open(void *mem, size_t size, const char *path)
{
    if (!mem || size < media_dec_size()) {
        return NULL;
    }
    media_dec_t *d = mem;
    memset(d, 0, sizeof(*d));
    d->format = media_format(path);
    if (!media_format_ok(d->format)) {
        return NULL;
    }
    hal_fs_entry_t st;
    if (hal_fs_stat(path, &st) < 0) {
        return NULL;
    }
    d->size = st.size;
    bool ok = false;
    if (d->format == MEDIA_FMT_WAV) {
        ok = wav_info_music(path, &d->u.wav.w);
        d->rate = d->u.wav.w.rate;
        d->total = d->u.wav.w.samples;
    }
    d->fd = hal_fs_open(path, HAL_FS_READ);
    if (d->fd < 0) {
        return NULL;
    }
#if PDA_HAS_MP3
    if (d->format == MEDIA_FMT_MP3) {
        ok = mp3_open(d);
    }
#endif
#if PDA_HAS_OPUS
    if (d->format == MEDIA_FMT_OPUS) {
        ok = opus_open(d);
    }
#endif
    if (!ok || d->rate == 0) {
        hal_fs_close(d->fd);
        return NULL;
    }
    return d;
}

uint32_t media_dec_rate(const media_dec_t *d)
{
    return d->rate;
}

static bool decode_more(media_dec_t *d)
{
    switch (d->format) {
#if PDA_HAS_MP3
    case MEDIA_FMT_MP3:
        return mp3_next(d);
#endif
#if PDA_HAS_OPUS
    case MEDIA_FMT_OPUS:
        return opus_next(d);
#endif
    case MEDIA_FMT_WAV:
        return wav_next(d);
    default:
        return false;
    }
}

int media_dec_read(media_dec_t *d, int16_t *lr, int frames)
{
    int out = 0;
    while (out < frames && !d->eof) {
        if (d->pcm_at >= d->pcm_n) {
            if (!decode_more(d)) {
                d->eof = true;
                break;
            }
            continue;
        }
        int n = d->pcm_n - d->pcm_at;
        if (n > frames - out) {
            n = frames - out;
        }
        const int16_t *p = d->pcm + d->pcm_at * d->channels;
        if (d->channels == 1) {
            for (int i = 0; i < n; i++) {
                lr[2 * (out + i)] = lr[2 * (out + i) + 1] = p[i];
            }
        } else {
            memcpy(lr + 2 * out, p, (size_t)n * 4u);
        }
        d->pcm_at += n;
        out += n;
        if (d->format != MEDIA_FMT_OPUS) {
            d->pos += (uint64_t)n; /* Opus counts as it decodes */
        }
    }
    return out > 0 ? out : d->bad ? -1 : 0;
}

uint32_t media_dec_pos_ms(const media_dec_t *d)
{
    uint64_t f = d->pos;
#if PDA_HAS_OPUS
    if (d->format == MEDIA_FMT_OPUS) { /* pos is where decoding is: take off what waits */
        uint64_t wait = (uint64_t)(d->pcm_n - d->pcm_at);
        f = f > wait ? f - wait : 0;
        f = f > d->u.opus.preskip ? f - d->u.opus.preskip : 0;
    }
#endif
    return d->rate ? (uint32_t)(f * 1000u / d->rate) : 0;
}

uint32_t media_dec_len_ms(const media_dec_t *d)
{
    return d->rate ? (uint32_t)(d->total * 1000u / d->rate) : 0;
}

bool media_dec_seek(media_dec_t *d, uint32_t ms)
{
    uint64_t frame = (uint64_t)ms * d->rate / 1000u;
    if (d->total && frame > d->total) {
        frame = d->total;
    }
    d->pcm_n = d->pcm_at = 0;
    d->eof = d->bad = false;
    switch (d->format) {
#if PDA_HAS_MP3
    case MEDIA_FMT_MP3:
        return mp3_seek(d, frame);
#endif
#if PDA_HAS_OPUS
    case MEDIA_FMT_OPUS:
        return opus_seek(d, frame);
#endif
    case MEDIA_FMT_WAV:
        d->pos = frame;
        return true;
    default:
        return false;
    }
}

void media_dec_close(media_dec_t *d)
{
    if (d && d->fd >= 0) {
        hal_fs_close(d->fd);
        d->fd = -1;
    }
}

/* ---- Tags ----------------------------------------------------------------------------------- */

/* Text in `enc` (ID3: 0 Latin-1, 1 UTF-16 with BOM, 2 UTF-16BE, 3 UTF-8) as UTF-8. */
static void to_utf8(int enc, const uint8_t *p, int n, char *out, int cap)
{
    int o = 0;
    bool be = enc == 2;
    if (enc == 1 && n >= 2) {
        be = p[0] == 0xFE && p[1] == 0xFF;
        p += 2;
        n -= 2;
    }
    for (int i = 0; i < n && o < cap - 4;) {
        uint32_t c;
        if (enc == 1 || enc == 2) {
            if (i + 1 >= n) {
                break;
            }
            c = be ? (uint32_t)(p[i] << 8 | p[i + 1]) : (uint32_t)(p[i] | p[i + 1] << 8);
            i += 2;
            if (c >= 0xD800 && c < 0xDC00 && i + 1 < n) { /* a pair */
                uint32_t lo = be ? (uint32_t)(p[i] << 8 | p[i + 1]) : (uint32_t)(p[i] | p[i + 1] << 8);
                if (lo >= 0xDC00 && lo < 0xE000) {
                    c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                    i += 2;
                }
            }
        } else if (enc == 3) {
            out[o++] = (char)p[i++];
            if (!out[o - 1]) {
                o--;
                break;
            }
            continue;
        } else {
            c = p[i++];
        }
        if (c == 0) {
            break;
        }
        if (c < 0x80) {
            out[o++] = (char)c;
        } else if (c < 0x800) {
            out[o++] = (char)(0xC0 | c >> 6);
            out[o++] = (char)(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out[o++] = (char)(0xE0 | c >> 12);
            out[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (c & 0x3F));
        } else {
            out[o++] = (char)(0xF0 | c >> 18);
            out[o++] = (char)(0x80 | ((c >> 12) & 0x3F));
            out[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (c & 0x3F));
        }
    }
    /* never cut a character: back off a partial one */
    while (o > 0 && ((uint8_t)out[o - 1] & 0xC0) == 0x80 && o >= cap - 4) {
        o--;
    }
    out[o] = '\0';
    while (o > 0 && out[o - 1] == ' ') { /* ID3v1 pads with spaces */
        out[--o] = '\0';
    }
}

static int track_no(const char *s)
{
    int n = 0;
    while (*s >= '0' && *s <= '9' && n < 10000) {
        n = n * 10 + (*s++ - '0');
    }
    return n;
}

static void id3v2_tags(int fd, media_tags_t *out)
{
    uint8_t h[10];
    if (read_at(fd, 0, h, 10) != 10) {
        return;
    }
    uint32_t size = id3v2_size(h);
    int ver = h[3];
    if (size == 0 || ver < 2 || ver > 4 || (h[5] & 0x80)) {
        return; /* none, or unsynchronised (rare): left out */
    }
    uint32_t at = 10, end = size;
    if (ver >= 3 && (h[5] & 0x40)) { /* an extended header */
        uint8_t e[4];
        if (read_at(fd, at, e, 4) != 4) {
            return;
        }
        uint32_t el = ver == 4 ? ((uint32_t)e[0] << 21 | (uint32_t)e[1] << 14 | (uint32_t)e[2] << 7 | e[3])
                               : get32be(e) + 4;
        at += el;
    }
    int hl = ver == 2 ? 6 : 10;
    for (int k = 0; k < 200 && at + (uint32_t)hl <= end; k++) {
        uint8_t f[10];
        if (read_at(fd, at, f, hl) != hl || f[0] == 0) {
            break;
        }
        uint32_t len;
        char id[5] = {0};
        if (ver == 2) {
            memcpy(id, f, 3);
            len = (uint32_t)f[3] << 16 | (uint32_t)f[4] << 8 | f[5];
        } else {
            memcpy(id, f, 4);
            len = ver == 4 ? ((uint32_t)f[4] << 21 | (uint32_t)f[5] << 14 | (uint32_t)f[6] << 7 | f[7])
                           : get32be(f + 4);
        }
        char *dst = NULL;
        bool track = false;
        if (!strcmp(id, "TIT2") || !strcmp(id, "TT2")) {
            dst = out->title;
        } else if (!strcmp(id, "TPE1") || !strcmp(id, "TP1")) {
            dst = out->artist;
        } else if (!strcmp(id, "TALB") || !strcmp(id, "TAL")) {
            dst = out->album;
        } else if (!strcmp(id, "TRCK") || !strcmp(id, "TRK")) {
            track = true;
        }
        if ((dst || track) && len > 1 && len < 1024) {
            uint8_t v[1024];
            if (read_at(fd, at + (uint32_t)hl, v, (int)len) == (int)len) {
                char t[MEDIA_TAG_MAX];
                to_utf8(v[0], v + 1, (int)len - 1, dst ? dst : t, MEDIA_TAG_MAX);
                if (track) {
                    out->track = track_no(t);
                }
            }
        }
        at += (uint32_t)hl + len;
    }
}

static void id3v1_tags(int fd, uint32_t size, media_tags_t *out)
{
    uint8_t t[128];
    if (size < 128 || read_at(fd, size - 128, t, 128) != 128 || memcmp(t, "TAG", 3) != 0) {
        return;
    }
    if (!out->title[0]) {
        to_utf8(0, t + 3, 30, out->title, MEDIA_TAG_MAX);
    }
    if (!out->artist[0]) {
        to_utf8(0, t + 33, 30, out->artist, MEDIA_TAG_MAX);
    }
    if (!out->album[0]) {
        to_utf8(0, t + 63, 30, out->album, MEDIA_TAG_MAX);
    }
    if (!out->track && t[125] == 0 && t[126]) {
        out->track = t[126];
    }
}

/* Vorbis comments ("KEY=value") of an OpusTags packet: as much as `buf` held. */
static void vorbis_tags(const uint8_t *p, int n, media_tags_t *out)
{
    if (n < 16 || memcmp(p, "OpusTags", 8) != 0) {
        return;
    }
    uint32_t at = 8, vl = get32le(p + 8);
    at += 4 + vl;
    if (at + 4 > (uint32_t)n) {
        return;
    }
    uint32_t count = get32le(p + at);
    at += 4;
    for (uint32_t i = 0; i < count && at + 4 <= (uint32_t)n; i++) {
        uint32_t l = get32le(p + at);
        at += 4;
        if (l > (uint32_t)n - at) {
            break;
        }
        const char *c = (const char *)p + at;
        struct {
            const char *key;
            char *dst;
        } k[] = {{"TITLE=", out->title}, {"ARTIST=", out->artist}, {"ALBUM=", out->album}};
        for (size_t j = 0; j < sizeof(k) / sizeof(k[0]); j++) {
            size_t kl = strlen(k[j].key);
            if (l > kl && !strncasecmp(c, k[j].key, kl) && !k[j].dst[0]) {
                to_utf8(3, (const uint8_t *)c + kl, (int)(l - kl), k[j].dst, MEDIA_TAG_MAX);
            }
        }
        if (l > 12 && !strncasecmp(c, "TRACKNUMBER=", 12)) {
            char t[16];
            int m = l - 12 < sizeof(t) - 1 ? (int)(l - 12) : (int)sizeof(t) - 1;
            memcpy(t, c + 12, (size_t)m);
            t[m] = '\0';
            out->track = track_no(t);
        }
        at += l;
    }
}

int media_tags(const char *path, media_tags_t *out)
{
    memset(out, 0, sizeof(*out));
    out->format = media_format(path);
    if (out->format == MEDIA_FMT_NONE) {
        return -1;
    }
    hal_fs_entry_t st;
    int rc = hal_fs_stat(path, &st);
    if (rc < 0) {
        return rc;
    }
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return fd;
    }
    if (out->format == MEDIA_FMT_MP3) {
        id3v2_tags(fd, out);
        id3v1_tags(fd, st.size, out);
#if PDA_HAS_MP3
        uint8_t small[1024];
        uint8_t *buf = s_scratch ? s_scratch : small;
        int cap = s_scratch ? s_scratch_n : (int)sizeof(small);
        uint32_t s0, e0, rate, xb;
        uint64_t frames;
        unsigned kbps;
        uint8_t toc[100];
        bool has;
        if (mp3_scan(fd, st.size, buf, cap, &s0, &e0, &frames, &rate, &kbps, toc, &has, &xb) &&
            rate) {
            out->length_ms = (int32_t)(frames * 1000u / rate);
        }
#endif
    } else if (out->format == MEDIA_FMT_OPUS) {
        /* the second packet, from the second page on (as much as fits) */
        uint8_t small[1024];
        uint8_t *buf = s_scratch ? s_scratch : small;
        int cap = s_scratch ? s_scratch_n : (int)sizeof(small);
        uint8_t h[27 + 255];
        int n = read_at(fd, 0, h, sizeof(h));
        if (n >= 27) {
            uint32_t p2 = 27u + h[26];
            for (int i = 0; i < h[26] && 27 + i < n; i++) {
                p2 += h[27 + i];
            }
            uint8_t h2[27 + 255];
            if (read_at(fd, p2, h2, sizeof(h2)) >= 27 && !memcmp(h2, "OggS", 4)) {
                int got = read_at(fd, p2 + 27 + h2[26], buf, cap);
                if (got > 0) {
                    vorbis_tags(buf, got, out);
                }
            }
            int head = 27 + h[26]; /* OpusHead: its pre-skip at 10 */
            uint32_t preskip = n >= head + 12 ? (uint32_t)(h[head + 10] | h[head + 11] << 8) : 0;
            /* the length from the last page's granule */
            uint8_t *tail = buf; /* the tags are read */
            uint32_t tcap = (uint32_t)cap;
            uint32_t from = st.size > tcap ? st.size - tcap : 0;
            int tn = read_at(fd, from, tail, (int)tcap);
            for (int i = tn - 27; i >= 0; i--) {
                if (!memcmp(tail + i, "OggS", 4)) {
                    int64_t g = get64le(tail + i + 6);
                    if (g > (int64_t)preskip) {
                        out->length_ms = (int32_t)(((uint64_t)g - preskip) * 1000u / OPUS_RATE);
                        break;
                    }
                }
            }
        }
    } else {
        wav_info_t w;
        if (wav_info_music(path, &w)) {
            out->length_ms = (int32_t)wav_ms(&w);
        }
    }
    hal_fs_close(fd);
    if (!out->title[0]) { /* the file's name, without folders or its ending */
        const char *b = strrchr(path, '/');
        b = b ? b + 1 : path;
        snprintf(out->title, sizeof(out->title), "%s", b);
        char *dot = strrchr(out->title, '.');
        if (dot && dot != out->title) {
            *dot = '\0';
        }
    }
    return 0;
}
