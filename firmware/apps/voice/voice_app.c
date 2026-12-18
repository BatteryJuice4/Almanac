/*
 * voice_app — Voice Memo: records from an expansion module's microphone into WAV files in
 * PDA/voice/ on the card, lists them, plays them on the audio module's speaker, renames and
 * deletes them, and links them into memos (docs/audio.md). Opens when the audio module is
 * plugged in; the camera module's microphone records too (no speaker, so no playing).
 *
 * Settings: "voice.gain" (0..100, 50 = as heard), "voice.volume" (0..100).
 */
#include "apps/voice/voice_app.h"

#include <stdio.h>
#include <string.h>

#include "apps/icons.h"
#include "apps/memo/memo.h"
#include "apps/memo/memo_db.h"
#include "apps/voice/voice_link.h"
#include "apps/trash/trash.h"
#include "hal.h"
#include "os/aout.h"
#include "os/tr.h"
#include "os/audio.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/exp.h"
#include "os/part.h"
#include "os/os.h"
#include "os/tz.h"
#include "os/wav.h"
#include "ui/draw.h"
#include "ui/form.h"
#include "pda.h"

#define TAG        "voice"
#define VOICE_DIR  "/sd/PDA/voice"
#define VOICE_MAX  1000 /* recordings listed (names on the app heap, ~68 KB) */
#define NAME_MAX_  HAL_FS_NAME_MAX
#define STATUS_Y   18
#define STATUS_H   58
#define LIST_Y     78
#define ROW_H      16
#define LIST_ROWS  8
#define MS_UNKNOWN 0xFFFFFFFFu

enum { ID_STATUS = 1, ID_TABLE, ID_SCROLL, ID_RECORD, ID_PLAY, ID_VOLUME, ID_VOL_LABEL };
enum { CMD_RENAME = 1, CMD_DELETE, CMD_MEMO, CMD_LEVEL, CMD_ABOUT };

typedef struct {
    char name[NAME_MAX_];
    uint32_t ms; /* MS_UNKNOWN until it is shown */
} rec_t;

static void status_draw(ui_widget_t *w);
static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel);
static void list_draw(ui_form_t *f);

static ui_gadget_t s_status_g = {status_draw, NULL};
static const uint8_t s_cols[] = {0, 40};
static ui_table_t s_table = {0, 2, 0, -1, ROW_H, s_cols, list_cell, NULL, ID_SCROLL};
static ui_scroll_t s_scroll;
static ui_range_t s_vol = {70, 0, 100, 10};

static ui_widget_t s_w[] = {
    {ID_STATUS, UI_GADGET, 0, {0, STATUS_Y, 240, STATUS_H}, NULL, NULL, 0, &s_status_g, UI_A_WIDE},
    {ID_TABLE,
     UI_TABLE,
     0,
     {0, LIST_Y, 228, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_table,
     UI_A_FILL},
    {ID_SCROLL,
     UI_SCROLL,
     0,
     {230, LIST_Y, 10, LIST_ROWS * ROW_H},
     NULL,
     NULL,
     0,
     &s_scroll,
     UI_A_RIGHT | UI_A_TALL},
    {ID_RECORD, UI_BUTTON, 0, {4, 220, 54, 18}, "Record", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_PLAY, UI_BUTTON, 0, {64, 220, 48, 18}, "Play", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_VOLUME, UI_SLIDER, 0, {150, 223, 86, 12}, NULL, NULL, 0, &s_vol, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_VOL_LABEL,
     UI_LABEL,
     UI_F_RIGHT,
     {116, 225, 32, 11},
     "Vol",
     &ui_font_small,
     0,
     NULL,
     UI_A_BOTTOM | UI_A_RIGHT},
};

static const ui_menu_item_t s_rec_items[] = {{CMD_RENAME, "Rename...", 'R'},
                                             {CMD_DELETE, "Delete...", 'D'},
                                             {0, NULL, 0},
                                             {CMD_MEMO, "Attach to New Memo", 'M'}};
static const ui_menu_item_t s_opt_items[] = {
    {CMD_LEVEL, "Recording Level...", 0}, {0, NULL, 0}, {CMD_ABOUT, "About Voice Memo", 0}};
static const ui_menu_t s_menus[] = {{"Record", s_rec_items, 4}, {"Options", s_opt_items, 3}};
static const ui_menubar_t s_menubar = {s_menus, 2};

static ui_form_t s_form = {
    .title = "Voice Memo",
    .widgets = s_w,
    .count = (int)(sizeof(s_w) / sizeof(s_w[0])),
    .menu = &s_menubar,
    .draw = list_draw,
};

/* State: the list and the session's memory are on the app heap. */
static rec_t *s_recs;
static int s_n;
static void *s_amem;
static bool s_open;           /* an audio session is open */
static char s_cur[NAME_MAX_]; /* the recording being made or played */
static uint32_t s_pos_ms;     /* where playing stopped, for the selected recording */
static int s_gain;
static bool s_kept; /* this app keeps the camera module powered (exp_keep_on) */

/* Asked by Memo Pad before switching here (survive the switch: not on the heap). */
static char s_for_memo[MEMO_NAME_MAX]; /* record for this memo, then link it and go back */
static char s_play_name[NAME_MAX_];    /* play this recording */
static bool s_auto;                    /* do one of those when the module answers */

/* Both directions go over the microphone's link, or without one the speaker's. */
static int link_feat(void)
{
    return part_src(PDA_FEAT_MICROPHONE) != PDA_HERE_NO ? PDA_FEAT_MICROPHONE : PDA_FEAT_SPEAKER;
}

static bool has_mic_module(void)
{
    return part_src(link_feat()) != PDA_HERE_NO;
}

/* Sound plays on the PDA's own outputs: the speaker, headphones, Bluetooth (os/aout.h). */
static bool local_play(void)
{
    int o = aout_current();
    return o == AOUT_SPEAKER || o == AOUT_HEADPHONES || o == AOUT_BLUETOOTH;
}

/* ---- Text ------------------------------------------------------------------------------ */

static void fmt_ms(uint32_t ms, char *out, int cap)
{
    uint32_t s = ms / 1000;
    if (s >= 3600) {
        snprintf(out, (size_t)cap, "%lu:%02lu:%02lu", (unsigned long)(s / 3600),
                 (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
    } else {
        snprintf(out, (size_t)cap, "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
    }
}

static void stem_of(const char *name, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s", name);
    size_t n = strlen(out);
    if (n > 4 && !strcmp(out + n - 4, ".wav")) {
        out[n - 4] = '\0';
    }
}

static void path_of(const char *name, char *out, int cap)
{
    snprintf(out, (size_t)cap, VOICE_DIR "/%s", name);
}

/* The recording's text, transcribed by Almanac Desktop: beside it, .txt for .wav (docs/audio.md
 * "Transcripts"). */
static void text_path_of(const char *name, char *out, int cap)
{
    char st[HAL_FS_PATH_MAX];
    stem_of(name, st, sizeof(st));
    size_t n = strlen(st);
    if (n > 4 && !strcmp(st + n - 4, ".WAV")) {
        st[n - 4] = '\0';
    }
    snprintf(out, (size_t)cap, VOICE_DIR "/%s.txt", st);
}

/* ---- The list -------------------------------------------------------------------------- */

static bool is_wav(const char *n)
{
    size_t l = strlen(n);
    return l > 4 && n[0] != '.' && (!strcmp(n + l - 4, ".wav") || !strcmp(n + l - 4, ".WAV"));
}

static int cmp_rec(const void *a, const void *b)
{
    return strcmp(((const rec_t *)a)->name, ((const rec_t *)b)->name);
}

static void sort_recs(void)
{
    /* Insertion sort: the list is short and nearly sorted (no qsort on the device's
     * heap rules needed). */
    for (int i = 1; i < s_n; i++) {
        rec_t t = s_recs[i];
        int j = i;
        while (j > 0 && cmp_rec(&s_recs[j - 1], &t) > 0) {
            s_recs[j] = s_recs[j - 1];
            j--;
        }
        s_recs[j] = t;
    }
}

static void load(void)
{
    s_n = 0;
    hal_fs_mkdir(VOICE_DIR);
    int dh = hal_fs_dir_open(VOICE_DIR);
    if (dh < 0) {
        return;
    }
    hal_fs_entry_t e;
    while (s_n < VOICE_MAX && hal_fs_dir_read(dh, &e) == 1) {
        if (!e.is_dir && is_wav(e.name)) {
            snprintf(s_recs[s_n].name, NAME_MAX_, "%s", e.name);
            s_recs[s_n].ms = MS_UNKNOWN;
            s_n++;
        }
    }
    hal_fs_dir_close(dh);
    sort_recs();
}

static int find_rec(const char *name)
{
    for (int i = 0; i < s_n; i++) {
        if (!strcmp(s_recs[i].name, name)) {
            return i;
        }
    }
    return -1;
}

static uint32_t rec_ms(int i)
{
    if (s_recs[i].ms == MS_UNKNOWN) {
        char p[HAL_FS_PATH_MAX];
        wav_info_t w;
        path_of(s_recs[i].name, p, sizeof(p));
        s_recs[i].ms = wav_info(p, &w) ? wav_ms(&w) : 0;
    }
    return s_recs[i].ms;
}

static const char *selected(void)
{
    return s_table.sel >= 0 && s_table.sel < s_n ? s_recs[s_table.sel].name : NULL;
}

static void list_cell(void *ctx, int row, int col, ui_rect_t r, bool sel)
{
    (void)ctx;
    if (row >= s_n) {
        return;
    }
    ui_color_t fg = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    const ui_font_t *f = &ui_font_std;
    int ty = ui_text_center_y(f, r.y, r.h);
    if (col == 0) {
        char st[NAME_MAX_];
        stem_of(s_recs[row].name, st, sizeof(st));
        ui_text_draw_trunc(f, r.x + 4, ty, st, r.w - 6, fg);
    } else {
        char t[16];
        fmt_ms(rec_ms(row) + 500, t, sizeof(t)); /* lengths to the nearest second */
        ui_text_draw(f, r.x + r.w - 4 - ui_text_width(f, t), ty, t, fg);
    }
}

static void list_draw(ui_form_t *f)
{
    (void)f;
    if (s_n == 0) {
        ui_rect_t r = ui_anchor_rect(ui_rect(0, LIST_Y + 40, 228, 16), UI_A_WIDE | UI_A_VCENTER);
        ui_draw_text_centered(&ui_font_std, r, "No recordings yet.", ui_role(UI_ROLE_TEXT));
    }
}

/* Selects row i (or none) and keeps it in view. */
static void select_row(int i)
{
    s_table.rows = (int16_t)s_n;
    s_table.sel = (int16_t)(i >= 0 && i < s_n ? i : -1);
    int rows = ui_form_get(&s_form, ID_TABLE)->r.h / ROW_H;
    if (i >= 0 && (i < s_table.top || i >= s_table.top + rows)) {
        s_table.top = (int16_t)(i - rows + 1 > 0 ? i - rows + 1 : 0);
    }
    if (s_table.top > s_n - rows) {
        s_table.top = (int16_t)(s_n - rows > 0 ? s_n - rows : 0);
    }
}

/* ---- Status ---------------------------------------------------------------------------- */

static bool can(unsigned caps)
{
    return s_open && audio_can(caps);
}

static bool can_play(void)
{
    return s_open && audio_can_play();
}

static int isqrt(int v)
{
    int r = 0;
    while ((r + 1) * (r + 1) <= v) {
        r++;
    }
    return r;
}

static void bar(int x, int y, int w, int h, int pct)
{
    ui_color_t fr = ui_role(UI_ROLE_FRAME);
    ui_fb_rect(x, y, w, h, fr);
    int fill = (w - 4) * (pct < 0 ? 0 : pct > 100 ? 100 : pct) / 100;
    if (fill > 0) {
        ui_fb_fill_rect(x + 2, y + 2, fill, h - 4, ui_role(UI_ROLE_ACCENT));
    }
}

static void status_draw(ui_widget_t *w)
{
    ui_rect_t r = w->r;
    ui_color_t fg = ui_role(UI_ROLE_TEXT);
    ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
    ui_fb_hline(r.x + 4, r.y + r.h - 2, r.w - 8, ui_role(UI_ROLE_FRAME));
    char t[24], u[24], line[96], st[NAME_MAX_];
    int x = r.x + 8;
    if (audio_recording()) {
        ui_text_draw(&ui_font_bold, x, r.y + 3, "Recording", fg);
        fmt_ms(audio_record_ms(), t, sizeof(t));
        ui_text_draw(&ui_font_large, r.x + r.w - 8 - ui_text_width(&ui_font_large, t), r.y + 2, t,
                     fg);
        bar(x, r.y + 26, r.w - 16, 10, isqrt(audio_level() * 100)); /* speech fills more of it */
        stem_of(s_cur, st, sizeof(st));
        ui_text_draw_trunc(&ui_font_small, x, r.y + 41, st, r.w - 16, fg);
        return;
    }
    const char *sel = audio_playing() ? s_cur : selected();
    if (sel) {
        int i = find_rec(sel);
        uint32_t len = audio_playing() ? audio_play_len_ms() : i >= 0 ? rec_ms(i) : 0;
        uint32_t at = audio_playing() ? audio_play_ms() : s_pos_ms;
        stem_of(sel, st, sizeof(st));
        ui_text_draw_trunc(&ui_font_bold, x, r.y + 3, st, r.w - 16, fg);
        fmt_ms(at, t, sizeof(t));
        fmt_ms(len + 500, u, sizeof(u));
        snprintf(line, sizeof(line), "%s / %s%s", t, u, audio_playing() ? "  Playing" : "");
        ui_text_draw(&ui_font_std, x, r.y + 20, line, fg);
        bar(x, r.y + 36, r.w - 16, 8, len ? (int)((uint64_t)at * 100 / len) : 0);
        return;
    }
    const char *m = part_provider(link_feat());
    if (!has_mic_module() && local_play()) {
        snprintf(line, sizeof(line), tr("Sound plays on: %s"), aout_name(aout_current()));
        ui_text_draw_trunc(&ui_font_bold, x, r.y + 3, line, r.w - 16, fg);
        ui_text_draw(&ui_font_std, x, r.y + 20, tr("Plug in the audio module to record."), fg);
    } else if (!has_mic_module()) {
        ui_text_draw(&ui_font_std, x, r.y + 4, "Plug in the audio module to record", fg);
        ui_text_draw(&ui_font_std, x, r.y + 18, "and play. The camera module records.", fg);
    } else if (!audio_ready()) {
        snprintf(line, sizeof(line), "%s: starting...", m);
        ui_text_draw(&ui_font_std, x, r.y + 4, line, fg);
    } else {
        const aud_info_t *in = audio_info();
        ui_text_draw(&ui_font_bold, x, r.y + 3, m, fg);
        snprintf(line, sizeof(line), "%s%s", in->caps & AUD_CAP_RECORD ? "Ready to record." : "",
                 in->caps & AUD_CAP_PLAY ? "" : " No speaker.");
        ui_text_draw(&ui_font_std, x, r.y + 20, line, fg);
    }
    snprintf(line, sizeof(line), "%d recording%s", s_n, s_n == 1 ? "" : "s");
    ui_text_draw(&ui_font_small, x, r.y + 40, line, fg);
}

static void draw_all(void)
{
    s_w[3].text = audio_recording() ? "Stop" : "Record";
    s_w[4].text = audio_playing() ? "Pause" : "Play";
    s_vol.value = (int16_t)cfg_get_int("voice.volume", 70);
    ui_form_draw(&s_form);
    ui_form_sync_scrollbars(&s_form);
}

static void draw_status(void)
{
    ui_form_draw_widget(&s_form, ID_STATUS);
}

/* ---- The module ------------------------------------------------------------------------ */

static void listener(audio_ev_t ev);

static void module_changed(void)
{
    bool want = has_mic_module();
    /* The camera module is powered only for its own app: keep it on while this one runs. */
    if (want != s_kept) {
        part_keep_on(PDA_FEAT_MICROPHONE, want);
        s_kept = want;
    }
    if (((want && part_powered(link_feat())) || local_play()) && !s_open) {
        audio_open(s_amem, audio_mem_size(), listener);
        s_open = true;
    } else if (!want && !local_play() && s_open) {
        audio_close();
        s_open = false;
    }
}

/* ---- Recording and playing ------------------------------------------------------------- */

static void back_to_memo(const char *memo_name)
{
    memo_open(memo_name);
    os_switch_app(&memo_app);
}

/* Adds the link line to the end of memo `name`. False if it could not be saved. */
static bool link_into_memo(const char *memo_name, const char *file, uint32_t ms)
{
    char *text = os_app_alloc(MEMO_TEXT_MAX);
    if (!text || !memo_db_init()) {
        return false;
    }
    memo_db_load();
    for (int i = 0; i < memo_db_count(); i++) {
        if (strcmp(memo_db_name(i), memo_name) != 0) {
            continue;
        }
        int len = memo_db_read(i, text, MEMO_TEXT_MAX);
        char link[300];
        int ll = voice_link_make(file, ms, link, sizeof(link));
        if (len < 0 || ll < 0 || len + ll + 3 >= MEMO_TEXT_MAX) {
            return false;
        }
        while (len > 0 && text[len - 1] == '\n') {
            len--;
        }
        snprintf(text + len, (size_t)(MEMO_TEXT_MAX - len), "\n%s\n", link);
        return memo_db_save_ex(i, text, memo_db_private(i)) >= 0;
    }
    return false;
}

static void start_recording(void)
{
    if (!can(AUD_CAP_RECORD)) {
        ui_alert(UI_ALERT_INFO, "Record",
                 "Plug in the audio module (or the camera module) to record.", "OK");
        draw_all();
        return;
    }
    if (s_n >= VOICE_MAX) {
        ui_alert(UI_ALERT_WARNING, "Record", "There are too many recordings. Delete some first.",
                 "OK");
        draw_all();
        return;
    }
    dt_t t;
    dt_from_secs(tz_now(), &t);
    snprintf(s_cur, sizeof(s_cur), "%04d-%02d-%02d_%02d-%02d-%02d.wav", t.year, t.month, t.day,
             t.hour, t.min, t.sec);
    char p[HAL_FS_PATH_MAX];
    path_of(s_cur, p, sizeof(p));
    if (audio_playing()) {
        audio_play_stop();
    }
    if (!audio_record(p, s_gain)) {
        ui_alert(UI_ALERT_WARNING, "Record", audio_error()[0] ? audio_error() : "Can't record.",
                 "OK");
    }
    draw_all();
}

static void stop_recording(bool by_itself)
{
    uint32_t ms = audio_record_stop();
    load();
    int i = find_rec(s_cur);
    if (i >= 0) {
        s_recs[i].ms = MS_UNKNOWN;
    }
    select_row(i);
    s_pos_ms = 0;
    if (by_itself) {
        ui_alert(UI_ALERT_WARNING, "Recording Stopped", audio_error(), "OK");
    } else if (audio_lost_blocks() > 0) {
        LOG_W(TAG, "%d blocks lost on the wire", audio_lost_blocks());
    }
    if (s_for_memo[0]) {
        char memo_name[MEMO_NAME_MAX];
        snprintf(memo_name, sizeof(memo_name), "%s", s_for_memo);
        s_for_memo[0] = '\0';
        if (!link_into_memo(memo_name, s_cur, ms)) {
            ui_alert(UI_ALERT_WARNING, "Voice Memo",
                     "The recording is saved, but the memo could not be changed.", "OK");
        }
        back_to_memo(memo_name);
        return;
    }
    draw_all();
}

static void play_selected(void)
{
    const char *sel = selected();
    if (!sel) {
        ui_alert(UI_ALERT_INFO, "Play", "Tap a recording first.", "OK");
        draw_all();
        return;
    }
    if (!can_play()) {
        ui_alert(UI_ALERT_INFO, "Play",
                 can(AUD_CAP_RECORD)
                     ? "This module has no speaker. Plug in the audio module to play."
                     : "Plug in the audio module to play.",
                 "OK");
        draw_all();
        return;
    }
    snprintf(s_cur, sizeof(s_cur), "%s", sel);
    char p[HAL_FS_PATH_MAX];
    path_of(sel, p, sizeof(p));
    if (!audio_play(p, s_pos_ms, s_vol.value)) {
        ui_alert(UI_ALERT_WARNING, "Play", audio_error(), "OK");
    }
    draw_all();
}

static void pause(void)
{
    s_pos_ms = audio_play_stop();
    draw_all();
}

static void listener(audio_ev_t ev)
{
    switch (ev) {
    case AUDIO_EV_INFO:
        if (s_auto) {
            s_auto = false;
            if (s_for_memo[0]) {
                if (can(AUD_CAP_RECORD)) {
                    start_recording();
                    return;
                }
            } else if (s_play_name[0]) {
                select_row(find_rec(s_play_name));
                s_play_name[0] = '\0';
                s_pos_ms = 0;
                if (can_play()) {
                    play_selected();
                    return;
                }
            }
        }
        draw_all();
        break;
    case AUDIO_EV_LEVEL:
        os_activity(); /* recording or playing counts as use: no auto-off */
        draw_status();
        break;
    case AUDIO_EV_PLAYED:
        s_pos_ms = 0;
        draw_all();
        break;
    case AUDIO_EV_PAUSED: /* the sound moved, or the headphones' pause button */
        s_pos_ms = audio_play_ms();
        draw_all();
        break;
    case AUDIO_EV_STOPPED:
        stop_recording(true);
        break;
    case AUDIO_EV_ERROR:
        ui_alert(UI_ALERT_WARNING, "Voice Memo", audio_error(), "OK");
        draw_all();
        break;
    }
}

/* ---- Rename, delete, memos ------------------------------------------------------------- */

static bool name_ok(const char *s)
{
    if (!s[0] || s[0] == '.' || strlen(s) > NAME_MAX_ - 5) {
        return false;
    }
    for (; *s; s++) {
        if (strchr("/\\:*?\"<>|", *s) || (unsigned char)*s < ' ') {
            return false;
        }
    }
    return true;
}

/* Changes the links in every memo from old to new. */
static void relink_memos(const char *old_file, const char *new_file)
{
    char *text = os_app_alloc(MEMO_TEXT_MAX);
    if (!text || !memo_db_init()) {
        return;
    }
    memo_db_load();
    for (int i = 0; i < memo_db_count(); i++) {
        int len = memo_db_read(i, text, MEMO_TEXT_MAX);
        if (len >= 0 && strstr(text, VOICE_LINK_DIR) &&
            voice_link_rename(text, MEMO_TEXT_MAX, old_file, new_file) > 0) {
            memo_db_save_ex(i, text, memo_db_private(i));
        }
    }
}

static void rename_selected(void)
{
    const char *sel = selected();
    if (!sel || audio_recording()) {
        return;
    }
    if (audio_playing()) {
        pause();
    }
    char old[NAME_MAX_], buf[NAME_MAX_ - 4];
    snprintf(old, sizeof(old), "%s", sel);
    stem_of(old, buf, sizeof(buf));
    for (;;) {
        if (!ui_prompt("Rename Recording", "Name:", buf, sizeof(buf))) {
            draw_all();
            return;
        }
        char name[NAME_MAX_], from[HAL_FS_PATH_MAX], to[HAL_FS_PATH_MAX];
        snprintf(name, sizeof(name), "%s.wav", buf);
        if (!strcmp(name, old)) {
            draw_all();
            return;
        }
        hal_fs_entry_t st;
        path_of(old, from, sizeof(from));
        path_of(name, to, sizeof(to));
        if (!name_ok(buf)) {
            ui_alert(UI_ALERT_WARNING, "Rename",
                     "A name can't be empty or have / \\ : * ? \" < > |.", "OK");
        } else if (hal_fs_stat(to, &st) >= 0) {
            ui_alert(UI_ALERT_WARNING, "Rename", "There is already a recording with that name.",
                     "OK");
        } else if (hal_fs_rename(from, to) < 0) {
            ui_alert(UI_ALERT_ERROR, "Rename", "The recording could not be renamed.", "OK");
            draw_all();
            return;
        } else {
            char t_from[HAL_FS_PATH_MAX], t_to[HAL_FS_PATH_MAX];
            text_path_of(old, t_from, sizeof(t_from));
            text_path_of(name, t_to, sizeof(t_to));
            if (hal_fs_stat(t_from, &st) >= 0) {
                hal_fs_rename(t_from, t_to); /* its text goes with it */
            }
            relink_memos(old, name);
            load();
            select_row(find_rec(name));
            draw_all();
            return;
        }
    }
}

static void delete_selected(void)
{
    const char *sel = selected();
    if (!sel || audio_recording()) {
        return;
    }
    char st[NAME_MAX_], msg[160];
    stem_of(sel, st, sizeof(st));
    snprintf(msg, sizeof(msg), "Delete \"%s\"? Memos that link to it keep the link.", st);
    if (ui_alert(UI_ALERT_CONFIRM, "Delete Recording", msg, "Delete|Cancel") == 0) {
        if (audio_playing()) {
            audio_play_stop();
        }
        char p[HAL_FS_PATH_MAX];
        path_of(sel, p, sizeof(p));
        int at = s_table.sel;
        if (!trash_file(TRASH_VOICE, p, false) && trash_gone_for_good() && hal_fs_remove(p) < 0) {
            ui_alert(UI_ALERT_ERROR, "Delete", "The recording could not be deleted.", "OK");
        } else {
            text_path_of(sel, p, sizeof(p));
            hal_fs_remove(p); /* its text, if Desktop made one: made again from the recording */
        }
        load();
        s_pos_ms = 0;
        select_row(at < s_n ? at : s_n - 1);
    }
    draw_all();
}

static void attach_new_memo(void)
{
    const char *sel = selected();
    if (!sel) {
        ui_alert(UI_ALERT_INFO, "Attach to New Memo", "Tap a recording first.", "OK");
        draw_all();
        return;
    }
    char *text = os_app_alloc(MEMO_TEXT_MAX);
    if (!text || !memo_db_init()) {
        return;
    }
    char st[NAME_MAX_], link[300];
    stem_of(sel, st, sizeof(st));
    if (voice_link_make(sel, rec_ms(s_table.sel), link, sizeof(link)) < 0) {
        return;
    }
    int len = snprintf(text, MEMO_TEXT_MAX, "Voice memo %s\n\n%s\n", st, link);
    /* With its text after the link, when Almanac Desktop transcribed it. */
    char tp[HAL_FS_PATH_MAX];
    text_path_of(sel, tp, sizeof(tp));
    int fd = hal_fs_open(tp, HAL_FS_READ);
    if (fd >= 0) {
        int room = MEMO_TEXT_MAX - 3 - len; /* a blank line before, a newline and the NUL after */
        int n = room > 0 ? hal_fs_read(fd, text + len + 1, room) : 0;
        hal_fs_close(fd);
        while (n > 0 && (text[len + n] == '\n' || text[len + n] == '\r' || text[len + n] == ' ')) {
            n--;
        }
        if (n > 0) {
            text[len] = '\n';
            len += 1 + n;
            text[len++] = '\n';
            text[len] = '\0';
        }
    }
    memo_db_load();
    int i = memo_db_save(-1, text);
    if (i < 0) {
        ui_alert(UI_ALERT_ERROR, "Attach to New Memo", "The memo could not be saved.", "OK");
        draw_all();
        return;
    }
    back_to_memo(memo_db_name(i));
}

static void choose_level(void)
{
    static const int gains[3] = {25, 50, 80};
    int b = ui_alert(UI_ALERT_CONFIRM, "Recording Level",
                     "How loud should recordings be? Low suits loud places, High a quiet voice "
                     "further away.",
                     "Low|Normal|High|Cancel");
    if (b >= 0 && b < 3) {
        s_gain = gains[b];
        cfg_set_int("voice.gain", s_gain);
        cfg_save();
    }
    draw_all();
}

/* ---- From Memo Pad --------------------------------------------------------------------- */

void voice_record_for_memo(const char *memo_name)
{
    snprintf(s_for_memo, sizeof(s_for_memo), "%s", memo_name);
    s_play_name[0] = '\0';
    s_auto = true;
}

void voice_play_file(const char *file)
{
    snprintf(s_play_name, sizeof(s_play_name), "%s", file);
    s_for_memo[0] = '\0';
    s_auto = true;
}

/* ---- App ------------------------------------------------------------------------------- */

static void voice_start(void)
{
    s_recs = os_app_alloc(VOICE_MAX * sizeof(rec_t));
    s_amem = os_app_alloc(audio_mem_size());
    s_open = false;
    if (!s_recs || !s_amem) {
        ui_alert(UI_ALERT_ERROR, "Voice Memo", "Not enough memory.", "OK");
        os_switch_app(os_home());
        return;
    }
    s_gain = cfg_get_int("voice.gain", 50);
    s_pos_ms = 0;
    s_table.top = 0;
    load();
    select_row(-1);
    if (s_play_name[0]) {
        select_row(find_rec(s_play_name)); /* shown while the module starts */
    }
    if (s_auto && !has_mic_module() && !(local_play() && s_play_name[0])) {
        s_auto = false;
        bool rec = s_for_memo[0] != '\0';
        s_for_memo[0] = s_play_name[0] = '\0';
        draw_all();
        ui_alert(UI_ALERT_INFO, "Voice Memo",
                 rec ? "Plug in the audio module (or the camera module) to record."
                     : "Plug in the audio module to play.",
                 "OK");
    }
    module_changed();
    if (s_auto && s_play_name[0] && local_play() && s_open) { /* no module to wait for */
        s_auto = false;
        select_row(find_rec(s_play_name));
        s_play_name[0] = '\0';
        s_pos_ms = 0;
        play_selected();
        return;
    }
    draw_all();
}

static void voice_stop(void)
{
    if (s_open) {
        audio_close(); /* a recording is kept */
        s_open = false;
    }
    if (s_kept) {
        part_keep_on(PDA_FEAT_MICROPHONE, false);
        s_kept = false;
    }
    s_recs = NULL;
    s_amem = NULL;
}

/* The UART data waiting after a modal dialog (which takes the events) is read now. */
static void drain(void)
{
    if (s_open) {
        evt_t e = {.type = EVT_EXP};
        e.ctl.id = HAL_EXP_EV_UART;
        audio_handle(&e);
    }
}

static void voice_handle(const evt_t *e)
{
    if (!s_recs) {
        return;
    }
    if (e->type == EVT_REDRAW) {
        draw_all();
        return;
    }
    if (e->type == EVT_AOUT && e->ctl.id == AOUT_EV_CHANGED) { /* sound goes elsewhere now */
        module_changed();
        draw_all();
        return;
    }
    if (part_news(e)) {
        if (s_open) {
            audio_handle(e);
        }
        if (e->ctl.id == EXP_EV_READY || e->ctl.id == EXP_EV_REMOVED) {
            bool was_rec = s_cur[0] && !audio_recording() &&
                           part_event(e, PDA_FEAT_MICROPHONE) == EXP_EV_REMOVED;
            module_changed();
            if (was_rec) {
                load();
            }
            draw_all();
        }
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    switch (e->type) {
    case EVT_TBL_SELECT:
        if (!audio_recording()) {
            if (audio_playing()) {
                audio_play_stop();
            }
            s_pos_ms = 0;
            select_row(e->ctl.value);
            draw_all();
        }
        break;
    case EVT_CTL_SELECT:
        if (e->ctl.id == ID_RECORD) {
            if (audio_recording()) {
                stop_recording(false);
            } else {
                start_recording();
            }
        } else if (e->ctl.id == ID_PLAY && !audio_recording()) {
            if (audio_playing()) {
                pause();
            } else {
                play_selected();
            }
        }
        break;
    case EVT_SCL_CHANGED:
        if (e->ctl.id == ID_VOLUME) {
            cfg_set_int("voice.volume", s_vol.value);
            cfg_save();
            audio_volume(s_vol.value);
        }
        break;
    case EVT_KEY_DOWN:
        if (e->key.code == KEY_UP || e->key.code == KEY_DOWN) {
            if (!audio_recording() && s_n) {
                int i = s_table.sel + (e->key.code == KEY_UP ? -1 : 1);
                if (s_table.sel < 0) {
                    i = e->key.code == KEY_UP ? s_n - 1 : 0;
                }
                if (i >= 0 && i < s_n) {
                    if (audio_playing()) {
                        audio_play_stop();
                    }
                    s_pos_ms = 0;
                    select_row(i);
                    draw_all();
                }
            }
        }
        break;
    case EVT_MENU:
        switch (e->ctl.id) {
        case CMD_RENAME:
            rename_selected();
            break;
        case CMD_DELETE:
            delete_selected();
            break;
        case CMD_MEMO:
            attach_new_memo();
            break;
        case CMD_LEVEL:
            choose_level();
            break;
        case CMD_ABOUT:
            ui_alert(UI_ALERT_INFO, "About Voice Memo",
                     "Recordings are WAV files in PDA/voice on the card. The audio module "
                     "records and plays; the camera module records. Memo Pad can record a "
                     "voice note into a memo and play it back.",
                     "OK");
            draw_all();
            break;
        }
        break;
    default:
        break;
    }
    drain();
}

const os_app_t voice_app = {
    .name = "voice",
    .title = "Voice Memo",
    .label = "Voice",
    .start = voice_start,
    .handle = voice_handle,
    .stop = voice_stop,
    .draw_icon = icon_voice,
    .flags = OS_APP_NEEDS_CARD | OS_APP_MODULE_OPTIONAL,
    .categories = PDA_CAT_ORGANIZER,
};
