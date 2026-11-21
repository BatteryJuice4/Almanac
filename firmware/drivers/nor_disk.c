#include "nor_disk.h"

#include <stddef.h>
#include <string.h>

#include "hal.h"

#define TAG "nor"

#define SECTORS_PER_BLOCK (NOR_BLOCK / 512u)
#define PAGES_PER_LOG     (NOR_BLOCK / NOR_PAGE)
#define REC_MAGIC         0x4A414450u /* "PDAJ" */

typedef struct {
    uint32_t magic;
    uint32_t seq;
    uint32_t target; /* data block */
    uint32_t slot;   /* journal slot holding its contents */
    uint32_t data_crc;
    uint32_t rec_crc; /* of the fields above */
} rec_t;

static const nor_flash_t *s_f;
static fat_blk_t s_blk;
static uint32_t s_data_blocks;

static uint8_t s_cache[NOR_BLOCK];
static uint32_t s_cache_blk = UINT32_MAX; /* UINT32_MAX: empty */
static bool s_dirty;

static uint8_t s_page[NOR_PAGE]; /* scratch: comparing, records */

static uint32_t s_seq;      /* newest record */
static uint32_t s_log;      /* log block in use (0..NOR_LOG_BLOCKS-1) */
static uint32_t s_log_page; /* next free page in it; PAGES_PER_LOG: full */
static uint32_t s_slot;     /* next journal slot */

/* ---- Helpers --------------------------------------------------------------------------- */

static uint32_t crc32(uint32_t crc, const uint8_t *p, uint32_t n)
{
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static uint32_t slot_block(uint32_t slot)
{
    return s_data_blocks + slot;
}

static uint32_t log_block(uint32_t log)
{
    return s_data_blocks + NOR_JOURNAL_SLOTS + log;
}

static bool rd(uint32_t block, uint32_t off, void *buf, uint32_t len)
{
    return s_f->read(s_f->ctx, block * NOR_BLOCK + off, buf, len);
}

/* Erases `block` and programs it with `data` (NOR_BLOCK bytes). */
static bool rewrite(uint32_t block, const uint8_t *data)
{
    return s_f->erase(s_f->ctx, block * NOR_BLOCK) &&
           s_f->program(s_f->ctx, block * NOR_BLOCK, data, NOR_BLOCK);
}

/* Compares flash `block` with `data`. */
static bool same(uint32_t block, const uint8_t *data, bool *equal)
{
    *equal = true;
    for (uint32_t off = 0; off < NOR_BLOCK; off += NOR_PAGE) {
        if (!rd(block, off, s_page, NOR_PAGE)) {
            return false;
        }
        if (memcmp(s_page, data + off, NOR_PAGE) != 0) {
            *equal = false;
            return true;
        }
    }
    return true;
}

static bool page_erased(const uint8_t *p)
{
    for (uint32_t i = 0; i < NOR_PAGE; i++) {
        if (p[i] != 0xFF) {
            return false;
        }
    }
    return true;
}

static bool rec_valid(const rec_t *r, uint32_t data_blocks)
{
    return r->magic == REC_MAGIC &&
           r->rec_crc == crc32(0, (const uint8_t *)r, offsetof(rec_t, rec_crc)) &&
           r->target < data_blocks && r->slot < NOR_JOURNAL_SLOTS;
}

/* Appends a record to the log, switching log blocks when the current one is full. */
static bool log_append(const rec_t *r)
{
    if (s_log_page >= PAGES_PER_LOG) {
        s_log = (s_log + 1) % NOR_LOG_BLOCKS;
        if (!s_f->erase(s_f->ctx, log_block(s_log) * NOR_BLOCK)) {
            return false;
        }
        s_log_page = 0;
    }
    memset(s_page, 0xFF, sizeof(s_page));
    memcpy(s_page, r, sizeof(*r));
    uint32_t page = s_log_page++; /* used even if the program fails half way */
    return s_f->program(s_f->ctx, log_block(s_log) * NOR_BLOCK + page * NOR_PAGE, s_page, NOR_PAGE);
}

/* Writes the cached block through the journal. */
static bool flush(void)
{
    if (!s_dirty) {
        return true;
    }
    bool equal;
    if (!same(s_cache_blk, s_cache, &equal)) {
        return false;
    }
    if (!equal) {
        uint32_t slot = s_slot;
        rec_t r = {REC_MAGIC, s_seq + 1, s_cache_blk, slot, crc32(0, s_cache, NOR_BLOCK), 0};
        r.rec_crc = crc32(0, (const uint8_t *)&r, offsetof(rec_t, rec_crc));
        if (!rewrite(slot_block(slot), s_cache) || !log_append(&r)) {
            return false;
        }
        s_seq = r.seq;
        s_slot = (slot + 1) % NOR_JOURNAL_SLOTS;
        if (!rewrite(s_cache_blk, s_cache)) {
            return false;
        }
    }
    s_dirty = false;
    return true;
}

/* ---- Mount and recovery ---------------------------------------------------------------- */

const fat_blk_t *nor_disk_mount(const nor_flash_t *f)
{
    if (!f || f->blocks < NOR_RESERVED + 16) {
        return NULL;
    }
    s_f = f;
    s_data_blocks = f->blocks - NOR_RESERVED;
    s_cache_blk = UINT32_MAX;
    s_dirty = false;

    /* Newest valid record across the log blocks. */
    rec_t best = {0};
    bool found = false;
    uint32_t best_log = 0, best_page = 0;
    for (uint32_t l = 0; l < NOR_LOG_BLOCKS; l++) {
        for (uint32_t p = 0; p < PAGES_PER_LOG; p++) {
            rec_t r;
            if (!rd(log_block(l), p * NOR_PAGE, &r, sizeof(r))) {
                return NULL;
            }
            if (rec_valid(&r, s_data_blocks) && (!found || r.seq > best.seq)) {
                best = r;
                best_log = l;
                best_page = p;
                found = true;
            }
        }
    }
    s_seq = found ? best.seq : 0;
    s_slot = found ? (best.slot + 1) % NOR_JOURNAL_SLOTS : 0;
    s_log = best_log;

    /* Next free page after the newest record; a half-programmed page is skipped. */
    s_log_page = PAGES_PER_LOG;
    for (uint32_t p = found ? best_page + 1 : 0; p < PAGES_PER_LOG; p++) {
        if (!rd(log_block(s_log), p * NOR_PAGE, s_page, NOR_PAGE)) {
            return NULL;
        }
        if (page_erased(s_page)) {
            s_log_page = p;
            break;
        }
    }

    /* Replay: the newest record's target must hold its slot's data. */
    if (found) {
        if (!rd(slot_block(best.slot), 0, s_cache, NOR_BLOCK)) {
            return NULL;
        }
        if (crc32(0, s_cache, NOR_BLOCK) == best.data_crc) {
            bool equal;
            if (!same(best.target, s_cache, &equal)) {
                return NULL;
            }
            if (!equal) {
                LOG_W(TAG, "finishing an interrupted write of block %lu",
                      (unsigned long)best.target);
                if (!rewrite(best.target, s_cache)) {
                    return NULL;
                }
            }
        } else {
            /* Cannot happen (the record is written after its data); keep the block. */
            LOG_E(TAG, "journal slot %lu does not match its record", (unsigned long)best.slot);
        }
    }

    s_blk.sectors = s_data_blocks * SECTORS_PER_BLOCK;
    return &s_blk;
}

/* ---- Sectors --------------------------------------------------------------------------- */

uint32_t nor_disk_sectors(void)
{
    return s_f ? s_data_blocks * SECTORS_PER_BLOCK : 0;
}

bool nor_disk_read(uint32_t lba, uint8_t *buf, uint32_t count)
{
    if (!s_f || lba + count > nor_disk_sectors() || lba + count < lba) {
        return false;
    }
    for (; count; count--, lba++, buf += 512) {
        uint32_t blk = lba / SECTORS_PER_BLOCK, off = (lba % SECTORS_PER_BLOCK) * 512;
        if (blk == s_cache_blk) {
            memcpy(buf, s_cache + off, 512);
        } else if (!rd(blk, off, buf, 512)) {
            return false;
        }
    }
    return true;
}

bool nor_disk_write(uint32_t lba, const uint8_t *buf, uint32_t count)
{
    if (!s_f || lba + count > nor_disk_sectors() || lba + count < lba) {
        return false;
    }
    for (; count; count--, lba++, buf += 512) {
        uint32_t blk = lba / SECTORS_PER_BLOCK, off = (lba % SECTORS_PER_BLOCK) * 512;
        if (blk != s_cache_blk) {
            if (!flush()) {
                return false;
            }
            s_cache_blk = UINT32_MAX;
            if (!rd(blk, 0, s_cache, NOR_BLOCK)) {
                return false;
            }
            s_cache_blk = blk;
        }
        memcpy(s_cache + off, buf, 512);
        s_dirty = true;
    }
    return true;
}

bool nor_disk_sync(void)
{
    return s_f && flush();
}

static bool blk_read(void *ctx, uint32_t lba, uint8_t *buf, uint32_t count)
{
    return nor_disk_read(lba, buf, count);
}

static bool blk_write(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t count)
{
    return nor_disk_write(lba, buf, count);
}

static bool blk_sync(void *ctx)
{
    return nor_disk_sync();
}

static fat_blk_t s_blk = {NULL, blk_read, blk_write, blk_sync, 0};
