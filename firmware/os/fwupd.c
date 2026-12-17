/*
 * fwupd.c — updates over Wi-Fi (fwupd.h). One thing at a time, in its own PSRAM area.
 */
#include "os/fwupd.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/air.h"
#include "os/cfg.h"
#include "os/fs.h"
#include "os/http.h"
#include "os/net.h"
#include "os/notify.h"
#include "os/os.h"
#include "os/safe.h"
#include "os/sha512.h"
#include "os/tr.h"

#define TAG      "fwupd"
#define CHUNK    (16u * 1024u) /* written each turn, so the screen keeps up */
#define FIRST_S  60            /* the first automatic check, after Wi-Fi joins */
#define RETRY_S  (6 * 3600)

#ifndef PDA_UPDATE_URL
#define PDA_UPDATE_URL ""
#endif

typedef enum { STEP_NONE, STEP_ERASE0, STEP_BODY, STEP_FIRST, STEP_VERIFY } step_t;

typedef struct {
    http_t http;
    char req[1024];
    char url[HTTP_URL_MAX];
    uint8_t head[FWIMG_HEAD_MAX];
    uint8_t sector[HAL_FW_SECTOR];
    uint8_t chunk[CHUNK];
} area_t;

_Static_assert(sizeof(area_t) <= HAL_FWUPD_AREA_BYTES, "hal.h: HAL_FWUPD_AREA_BYTES");

static area_t *s_a;
static fwupd_state_t s_state;
static fwimg_manifest_t s_m;
static char s_error[96];
static bool s_by_user; /* the check was asked for (no notification) */
static int s_fd = -1;
static uint32_t s_head_len, s_off;
static step_t s_step;
static sha512_t s_sum;
static bool s_trial;
static bool s_older; /* the file being installed is older than this version */
static uint64_t s_started;

static bool area(void)
{
    if (!s_a) {
        size_t size = 0;
        void *a = hal_fwupd_area(&size);
        if (size >= sizeof(area_t)) {
            s_a = a;
        }
    }
    return s_a != NULL;
}

static bool failed(const char *why)
{
    snprintf(s_error, sizeof(s_error), "%s", why);
    s_state = FWUPD_FAILED;
    LOG_W(TAG, "%s", why);
    if (s_fd >= 0) {
        hal_fs_close(s_fd);
        s_fd = -1;
    }
    return false;
}

static int failed_n(const char *why)
{
    failed(why);
    return FWUPD_REFUSED;
}

/* ---- Settings ---- */

void fwupd_address(char *out, int cap)
{
    char line[HTTP_URL_MAX];
    int n = fs_read_file(FWUPD_URL_FILE, line, sizeof(line) - 1);
    if (n > 0) {
        line[n] = '\0';
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0]) {
            snprintf(out, (size_t)cap, "%s", line);
            return;
        }
    }
    snprintf(out, (size_t)cap, "%s", PDA_UPDATE_URL);
}

bool fwupd_set_address(const char *url)
{
    if (!url[0]) {
        hal_fs_remove(FWUPD_URL_FILE);
        return true;
    }
    if (strncmp(url, "https://", 8) || strlen(url) > HTTP_URL_MAX - 64) {
        return false;
    }
    return fs_write_file(FWUPD_URL_FILE, url, (int)strlen(url)) >= 0;
}

bool fwupd_auto(void)
{
    return cfg_get_bool("upd.auto", true);
}

void fwupd_set_auto(bool on)
{
    cfg_set_bool("upd.auto", on);
    cfg_save();
}

bool fwupd_supported(void)
{
    return hal_fw_slot() > 0 && fwimg_key() != NULL;
}

fwupd_state_t fwupd_state(void)
{
    return s_state;
}

const fwimg_manifest_t *fwupd_manifest(void)
{
    return &s_m;
}

const char *fwupd_error(void)
{
    return s_error;
}

int fwupd_progress(void)
{
    if (s_state == FWUPD_DOWNLOADING && s_a) {
        uint32_t total = s_head_len + s_m.size;
        uint32_t got = (uint32_t)(s_a->http.len < 0 ? 0 : s_a->http.len);
        return total ? (int)((uint64_t)(got > total ? total : got) * 100 / total) : 0;
    }
    if (s_state == FWUPD_WRITING && s_m.size) {
        /* writing is two thirds of it, reading back the rest */
        uint64_t done = s_step == STEP_VERIFY ? (uint64_t)s_m.size * 2 + s_off
                                              : (uint64_t)(s_off > s_m.size ? s_m.size : s_off) * 2;
        return (int)(done * 100 / ((uint64_t)s_m.size * 3));
    }
    return s_state == FWUPD_READY ? 100 : 0;
}

/* ---- At start ---- */

void fwupd_init(void)
{
    s_state = FWUPD_IDLE;
    s_fd = -1;
    s_step = STEP_NONE;
    s_older = false;
    s_trial = hal_fw_trial();
    s_started = hal_time_ms();
    char note[160];
    int n = fs_read_file(FWUPD_NOTE, note, sizeof(note) - 1);
    if (n <= 0 || s_trial) {
        return; /* a trial: the note is read once it is kept (fwupd_tick) */
    }
    note[n] = '\0';
    unsigned build = 0;
    char version[48] = "";
    hal_fw_id_t id;
    hal_fw_id(&id);
    hal_fs_remove(FWUPD_NOTE);
    if (sscanf(note, "build %u version %47[^\n]", &build, version) == 2 && build != id.build) {
        char text[NOTIFY_TEXT];
        snprintf(text, sizeof(text), tr("%s didn't start: back to %s."),
                 version, id.version);
        notify_post("update", tr("Update undone"), text);
        LOG_W(TAG, "%s didn't start: back on %s", version, id.version);
    }
}

static void keep(void)
{
    s_trial = false;
    if (!hal_fw_keep()) {
        return;
    }
    hal_fw_id_t id;
    hal_fw_id(&id);
    char note[160];
    int n = fs_read_file(FWUPD_NOTE, note, sizeof(note) - 1);
    note[n > 0 ? n : 0] = '\0';
    if (strstr(note, "\nolder")) {
        /* A downgrade: the newer image in the other slot would be the boot ROM's choice at the
         * next start (the higher version wins), so it can no longer start. */
        if (!hal_fw_erase(0, HAL_FW_SECTOR)) {
            LOG_W(TAG, "the newer version in the other slot couldn't be erased");
        }
    }
    hal_fs_remove(FWUPD_NOTE);
    char text[NOTIFY_TEXT];
    snprintf(text, sizeof(text), tr("The Almanac now runs %s."), id.version);
    notify_post("update", tr("Updated"), text);
    LOG_I(TAG, "kept %s", id.version);
}

/* ---- Checking ---- */

static bool joined(void)
{
    if (!net_enabled() || hal_wifi_state() != HAL_WIFI_CONNECTED) {
        return failed("Wi-Fi is not connected.");
    }
    return true;
}

static bool busy(void)
{
    return s_state == FWUPD_CHECKING || s_state == FWUPD_DOWNLOADING || s_state == FWUPD_WRITING;
}

static bool start_check(bool by_user)
{
    if (busy()) {
        return true;
    }
    if (!area()) {
        return failed("There is no memory for it.");
    }
    if (!fwimg_key() || !hal_fw_slot()) {
        return failed("This Almanac can only be updated over USB.");
    }
    char base[HTTP_URL_MAX];
    fwupd_address(base, sizeof(base));
    if (!base[0]) {
        return failed("No update address is set.");
    }
    if (!joined()) {
        return false;
    }
    hal_fw_id_t id;
    hal_fw_id(&id);
    if (strlen(base) + strlen(id.device) + 6 >= sizeof(s_a->url)) {
        return failed("The update address can't be used.");
    }
    strcpy(s_a->url, base);
    if (base[strlen(base) - 1] != '/') {
        strcat(s_a->url, "/");
    }
    strcat(s_a->url, id.device);
    strcat(s_a->url, ".fwh");
    if (!http_get(&s_a->http, s_a->url, NULL, NULL, (char *)s_a->head, sizeof(s_a->head))) {
        return failed("The update address can't be used.");
    }
    s_by_user = by_user;
    s_state = FWUPD_CHECKING;
    cfg_set_int("upd.last", (int32_t)hal_rtc_get());
    LOG_I(TAG, "checking %s", s_a->url);
    return true;
}

bool fwupd_check(void)
{
    return start_check(true);
}

/* A header's manifest that this device can take; false with the reason. */
static bool usable(const uint8_t *head, int len, bool newer_only)
{
    int rc = fwimg_check(head, len, fwimg_key(), &s_m);
    if (rc == FWIMG_E_SIGNATURE) {
        return failed("It isn't signed by the Almanac's maker.");
    }
    if (rc != FWIMG_OK) {
        return failed(rc == FWIMG_E_NOKEY ? "This Almanac can only be updated over USB."
                                          : "It isn't an update the Almanac understands.");
    }
    hal_fw_id_t id;
    hal_fw_id(&id);
    if (strcmp(s_m.device, id.device)) {
        return failed("It is for another kind of Almanac.");
    }
    if (s_m.size > hal_fw_slot()) {
        return failed("It is too big for this Almanac.");
    }
    if (newer_only && s_m.build <= id.build) {
        return failed("That version or a newer one is already installed.");
    }
    return true;
}

static void checked(void)
{
    http_t *r = &s_a->http;
    if (r->err) {
        failed(r->err == HTTP_E_TIMEOUT ? "The update server didn't answer."
                                        : "The update server couldn't be reached.");
        return;
    }
    if (r->status == 404) {
        failed("There are no updates for this Almanac.");
        return;
    }
    if (r->status != 200) {
        failed("The update server couldn't be reached.");
        return;
    }
    hal_fw_id_t id;
    hal_fw_id(&id);
    if (!usable(s_a->head, r->len, false)) {
        return;
    }
    s_head_len = (uint32_t)r->len; /* the .fwu file starts with the same header */
    if (s_m.build <= id.build) {
        s_state = FWUPD_CURRENT;
        return;
    }
    s_state = FWUPD_AVAILABLE;
    LOG_I(TAG, "%s (build %u) is available", s_m.version, (unsigned)s_m.build);
    if (!s_by_user && cfg_get_int("upd.told", 0) != (int32_t)s_m.build) {
        cfg_set_int("upd.told", (int32_t)s_m.build);
        char text[NOTIFY_TEXT];
        snprintf(text, sizeof(text), tr("Version %s can be installed."), s_m.version);
        notify_post("update", tr("Software update"), text);
    }
}

/* ---- Downloading ---- */

static int to_file(void *ctx, const char *data, int n)
{
    (void)ctx;
    return hal_fs_write(s_fd, data, n) == n ? 0 : -1;
}

bool fwupd_download(void)
{
    if (s_state != FWUPD_AVAILABLE || !area()) {
        return false;
    }
    if (!joined()) {
        return false;
    }
    fs_mkdirs("/sd/PDA/.cache");
    s_fd = hal_fs_open(FWUPD_CACHE, HAL_FS_WRITE);
    if (s_fd < 0) {
        return failed("The card can't be written.");
    }
    /* the file's address is beside the header's */
    char *slash = strrchr(s_a->url, '/');
    if (!slash || (size_t)(slash + 1 - s_a->url) + strlen(s_m.file) >= sizeof(s_a->url)) {
        return failed("The update address can't be used.");
    }
    strcpy(slash + 1, s_m.file);
    http_opts_t o = {.req_buf = s_a->req,
                     .req_cap = sizeof(s_a->req),
                     .buf = (char *)s_a->chunk,
                     .cap = sizeof(s_a->chunk),
                     .limit = (int32_t)(FWIMG_HEAD_MAX + s_m.size),
                     .max_redirects = 3,
                     .sink = to_file};
    if (!http_request(&s_a->http, s_a->url, &o)) {
        return failed("The update address can't be used.");
    }
    s_state = FWUPD_DOWNLOADING;
    LOG_I(TAG, "downloading %s", s_a->url);
    return true;
}

static void downloaded(void)
{
    http_t *r = &s_a->http;
    int rc = hal_fs_close(s_fd);
    s_fd = -1;
    if (r->err || r->status != 200 || rc < 0) {
        failed(rc < 0 || r->err == HTTP_E_MEM ? "The card is full or can't be written."
               : r->err == HTTP_E_TIMEOUT     ? "The update server didn't answer."
               : r->err == HTTP_E_TOO_BIG     ? "It is too big for this Almanac."
                                              : "The download didn't finish.");
        hal_fs_remove(FWUPD_CACHE);
        return;
    }
    uint32_t want = s_m.build;
    int got = fwupd_install_file(FWUPD_CACHE, false);
    if (got == FWUPD_OLDER || (got == FWUPD_STARTED && s_m.build != want)) {
        fwupd_cancel();
        failed("The download isn't the version that was found.");
    }
}

void fwupd_cancel(void)
{
    if (s_state == FWUPD_CHECKING || s_state == FWUPD_DOWNLOADING) {
        http_cancel(&s_a->http);
    }
    if (s_fd >= 0) {
        hal_fs_close(s_fd);
        s_fd = -1;
    }
    if (s_state == FWUPD_DOWNLOADING) {
        hal_fs_remove(FWUPD_CACHE);
    }
    if (s_state != FWUPD_WRITING) {
        s_state = FWUPD_IDLE;
    }
}

/* ---- Writing ---- */

int fwupd_install_file(const char *path, bool older_ok)
{
    if (busy() && s_state != FWUPD_DOWNLOADING) {
        return FWUPD_REFUSED;
    }
    if (!area()) {
        return failed_n("There is no memory for it.");
    }
    if (!hal_fw_slot()) {
        return failed_n("This Almanac can only be updated over USB.");
    }
    s_fd = hal_fs_open(path, HAL_FS_READ);
    if (s_fd < 0) {
        return failed_n("The file can't be read.");
    }
    int len = hal_fs_read(s_fd, s_a->head, 8);
    int head = len == 8 ? fwimg_head_len(s_a->head) : -1;
    if (head < 0 || hal_fs_read(s_fd, s_a->head + 8, head - 8) != head - 8) {
        return failed_n("It isn't an update the Almanac understands.");
    }
    if (!usable(s_a->head, head, false)) {
        return FWUPD_REFUSED;
    }
    hal_fw_id_t id;
    hal_fw_id(&id);
    if (s_m.build == id.build) {
        return failed_n("That version is already installed.");
    }
    if (s_m.build < id.build && !older_ok) {
        hal_fs_close(s_fd); /* the page asks first (fwupd_manifest() has the version) */
        s_fd = -1;
        if (s_state == FWUPD_DOWNLOADING) {
            s_state = FWUPD_IDLE;
        }
        return FWUPD_OLDER;
    }
    s_older = s_m.build < id.build;
    hal_fs_entry_t st;
    if (hal_fs_stat(path, &st) < 0 || st.size != (uint32_t)head + s_m.size) {
        return failed_n("The file is cut short or too long.");
    }
    s_head_len = (uint32_t)head;
    s_off = 0;
    s_step = STEP_ERASE0;
    s_state = FWUPD_WRITING;
    LOG_I(TAG, "writing %s (%lu bytes) into the other slot%s", s_m.version, (unsigned long)s_m.size,
          s_older ? ", older than this one" : "");
    return FWUPD_STARTED;
}

/* Bytes [off, off+n) of the image from the file into buf, the rest of the last page 0xFF. */
static bool image_part(uint32_t off, uint8_t *buf, uint32_t n)
{
    uint32_t have = off >= s_m.size ? 0 : s_m.size - off;
    uint32_t take = have < n ? have : n;
    memset(buf, 0xFF, n);
    return hal_fs_seek(s_fd, s_head_len + off) == (int32_t)(s_head_len + off) &&
           hal_fs_read(s_fd, buf, (int)take) == (int)take;
}

static bool write_sector(uint32_t off)
{
    if (!image_part(off, s_a->sector, HAL_FW_SECTOR)) {
        return failed("The file can't be read.");
    }
    if ((off && !hal_fw_erase(off, HAL_FW_SECTOR)) ||
        !hal_fw_write(off, s_a->sector, HAL_FW_SECTOR)) {
        return failed("The update couldn't be written. Nothing has changed.");
    }
    return true;
}

static void write_turn(void)
{
    switch (s_step) {
    case STEP_ERASE0: /* first: the old image in that slot can no longer start */
        if (!hal_fw_erase(0, HAL_FW_SECTOR)) {
            failed("The update couldn't be written. Nothing has changed.");
            return;
        }
        s_off = HAL_FW_SECTOR;
        s_step = STEP_BODY;
        return;
    case STEP_BODY:
        for (uint32_t done = 0; done < CHUNK && s_off < s_m.size; done += HAL_FW_SECTOR) {
            if (!write_sector(s_off)) {
                return;
            }
            s_off += HAL_FW_SECTOR;
        }
        if (s_off >= s_m.size) {
            s_step = STEP_FIRST;
        }
        return;
    case STEP_FIRST: /* last: the sector that makes it an image */
        if (!write_sector(0)) {
            return;
        }
        hal_fs_close(s_fd);
        s_fd = -1;
        sha512_init(&s_sum);
        s_off = 0;
        s_step = STEP_VERIFY;
        return;
    case STEP_VERIFY: {
        uint32_t n = s_m.size - s_off < CHUNK ? s_m.size - s_off : CHUNK;
        hal_fw_read(s_off, s_a->chunk, n);
        sha512_update(&s_sum, s_a->chunk, n);
        s_off += n;
        if (s_off >= s_m.size) {
            uint8_t sum[64];
            sha512_final(&s_sum, sum);
            s_step = STEP_NONE;
            if (memcmp(sum, s_m.sha512, 64)) {
                hal_fw_erase(0, HAL_FW_SECTOR); /* never started */
                failed("The update is damaged. Nothing has changed.");
                return;
            }
            s_state = FWUPD_READY;
            LOG_I(TAG, "%s is written and checked", s_m.version);
        }
        return;
    }
    default:
        return;
    }
}

void fwupd_restart(void)
{
    if (s_state != FWUPD_READY) {
        return;
    }
    char note[96];
    int n = snprintf(note, sizeof(note), "build %u version %s\n%s", (unsigned)s_m.build, s_m.version,
                     s_older ? "older\n" : "");
    fs_write_file(FWUPD_NOTE, note, n);
    hal_fs_remove(FWUPD_CACHE);
    cfg_save();
    safe_clean_stop(); /* a restart asked for is not a crash */
    if (!hal_fw_start()) {
        hal_fs_remove(FWUPD_NOTE);
        failed("The new version couldn't be started.");
    }
}

/* ---- The service's turns ---- */

static void auto_check(void)
{
    if (!fwupd_auto() || s_state != FWUPD_IDLE || os_background() || air_on() ||
        !fwupd_supported() || !net_enabled() || hal_wifi_state() != HAL_WIFI_CONNECTED) {
        return;
    }
    int64_t now = hal_rtc_get(), last = cfg_get_int("upd.last", 0);
    if (now < last + FWUPD_EVERY_S && now >= last) {
        return;
    }
    if (hal_time_ms() < s_started + FIRST_S * 1000ull) {
        return; /* let a fresh start settle first */
    }
    char base[8];
    fwupd_address(base, sizeof(base));
    if (base[0]) {
        start_check(false);
        if (s_state == FWUPD_FAILED) {
            s_state = FWUPD_IDLE; /* nobody asked: no message */
            cfg_set_int("upd.last", (int32_t)(now - FWUPD_EVERY_S + RETRY_S));
        }
    }
}

void fwupd_tick(void)
{
    if (s_trial && hal_time_ms() >= s_started + FWUPD_KEEP_MS) {
        keep();
    }
    switch (s_state) {
    case FWUPD_CHECKING:
    case FWUPD_DOWNLOADING:
        http_tick(&s_a->http);
        if (http_done(&s_a->http)) {
            if (s_state == FWUPD_CHECKING) {
                checked();
            } else {
                downloaded();
            }
            if (!s_by_user && s_state == FWUPD_FAILED) {
                s_state = FWUPD_IDLE;
            }
        }
        return;
    case FWUPD_WRITING:
        write_turn();
        return;
    default:
        auto_check();
        return;
    }
}

bool fwupd_handle(const evt_t *e)
{
    if ((s_state != FWUPD_CHECKING && s_state != FWUPD_DOWNLOADING) ||
        !http_handle(&s_a->http, e)) {
        return false;
    }
    if (http_done(&s_a->http)) {
        fwupd_tick();
    }
    return true;
}

int32_t fwupd_wait_ms(void)
{
    int32_t t = -1;
    if (s_trial) {
        uint64_t due = s_started + FWUPD_KEEP_MS, now = hal_time_ms();
        t = now >= due ? 0 : (int32_t)(due - now);
    }
    if (s_state == FWUPD_WRITING) {
        return 0;
    }
    if (s_state == FWUPD_CHECKING || s_state == FWUPD_DOWNLOADING) {
        int32_t h = http_wait_ms(&s_a->http);
        if (h >= 0 && (t < 0 || h < t)) {
            t = h;
        }
    }
    return t;
}
