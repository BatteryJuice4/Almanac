/*
 * nowplaying.c — Now Playing (nowplaying.h). Refreshed each second while it plays. Its controls
 * are laid out as the players of card apps are (the Apps' crates/player, Music and Bible): the
 * place slider with the time played and the time left, then « -15s Pause +30s ».
 */
#include "apps/nowplaying/nowplaying.h"

#include <stdio.h>
#include <string.h>

#include "apps/sounds/sounds_app.h"
#include "hal.h"
#include "os/aout.h"
#include "os/cfg.h"
#include "os/media.h"
#include "os/pkg.h"
#include "os/tr.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/theme.h"

enum { ID_POS = 1, ID_BACK, ID_REW, ID_PLAY, ID_FWD, ID_NEXT, ID_STOP, ID_VOL_L, ID_VOL, ID_DONE, ID_OPEN };

#define REW_MS 15000 /* -15s */
#define FWD_MS 30000 /* +30s */

#define TEXT_Y 22
#define POS_Y  112

static const os_app_t *s_prev;
static char s_open[48];
static ui_range_t s_pos = {0, 0, 1, 10};
static ui_range_t s_vol = {70, 0, 100, 10};

static ui_widget_t s_w[] = {
    {ID_POS, UI_SLIDER, 0, {8, POS_Y, 224, 12}, NULL, NULL, 0, &s_pos, UI_A_WIDE},
    /* « the one before (or this one's start), » the next */
    {ID_BACK, UI_BUTTON, 0, {16, 146, 30, 20}, "\xc2\xab", NULL, 0, NULL, UI_A_HCENTER},
    {ID_REW, UI_BUTTON, 0, {50, 146, 42, 20}, "-15s", NULL, 0, NULL, UI_A_HCENTER},
    {ID_PLAY, UI_BUTTON, 0, {96, 146, 48, 20}, "Pause", NULL, 0, NULL, UI_A_HCENTER},
    {ID_FWD, UI_BUTTON, 0, {148, 146, 42, 20}, "+30s", NULL, 0, NULL, UI_A_HCENTER},
    {ID_NEXT, UI_BUTTON, 0, {194, 146, 30, 20}, "\xc2\xbb", NULL, 0, NULL, UI_A_HCENTER},
    {ID_STOP, UI_BUTTON, 0, {190, 220, 46, 18}, "Stop", NULL, 0, NULL, UI_A_BOTTOM | UI_A_RIGHT},
    {ID_VOL_L, UI_LABEL, UI_F_RIGHT, {4, 186, 70, 14}, "Volume:", &ui_font_bold, 0, NULL},
    {ID_VOL, UI_SLIDER, 0, {80, 187, 150, 12}, NULL, NULL, 0, &s_vol, UI_A_WIDE},
    {ID_DONE, UI_BUTTON, 0, {4, 220, 40, 18}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    {ID_OPEN, UI_BUTTON, 0, {50, 220, 120, 18}, s_open, NULL, 0, NULL, UI_A_BOTTOM},
};

enum { CMD_SOUNDS = 1 };
static const ui_menu_item_t s_opt_items[] = {{CMD_SOUNDS, "Sound Settings...", 0}};
static const ui_menu_t s_menus[] = {{"Options", s_opt_items, 1}};
static const ui_menubar_t s_menubar = {s_menus, 1};

static void np_draw(ui_form_t *f);

static ui_form_t s_form = {
    .title = "Now Playing",
    .widgets = s_w,
    .count = 11,
    .menu = &s_menubar,
    .draw = np_draw,
};

static void mmss(uint32_t ms, char *out, int cap)
{
    uint32_t s = ms / 1000;
    if (s >= 3600) {
        snprintf(out, (size_t)cap, "%u:%02u:%02u", (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60));
    } else {
        snprintf(out, (size_t)cap, "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
    }
}

static const pkg_t *owner(void)
{
    const char *id = media_owner();
    return id[0] ? pkg_find(id) : NULL;
}

static void sync(void)
{
    bool on = media_has_queue();
    uint32_t len = media_len_ms();
    s_pos.max = (int16_t)(len > 1000 ? (len / 1000 > 32000 ? 32000 : len / 1000) : 1);
    uint32_t pos = media_pos_ms() / 1000;
    s_pos.value = (int16_t)(pos > (uint32_t)s_pos.max ? (uint32_t)s_pos.max : pos);
    s_vol.value = (int16_t)cfg_get_int("voice.volume", 70);
    s_w[ID_PLAY - 1].text = media_state() == MEDIA_PLAYING ? "Pause" : "Play";
    for (int i = ID_POS; i <= ID_STOP; i++) {
        s_w[i - 1].flags = (uint16_t)((s_w[i - 1].flags & ~UI_F_HIDDEN) | (on ? 0 : UI_F_HIDDEN));
    }
    const pkg_t *p = owner();
    if (p) {
        snprintf(s_open, sizeof(s_open), "%s %s", tr("Open"), p->info.name);
    }
    s_w[ID_OPEN - 1].flags = p && on ? 0 : UI_F_HIDDEN;
}

static void line(int y, const ui_font_t *font, const char *text)
{
    ui_text_draw_n(font, 8, y, text, ui_text_fit(font, text, ui_fb_width() - 16), ui_role(UI_ROLE_TEXT));
}

static void np_draw(ui_form_t *f)
{
    (void)f;
    if (!media_has_queue()) {
        line(TEXT_Y + 20, &ui_font_bold, tr("Nothing is playing."));
        line(TEXT_Y + 40, &ui_font_small, tr("Music and podcast apps show here."));
        return;
    }
    const media_tags_t *t = media_now();
    line(TEXT_Y, &ui_font_large, t->title);
    line(TEXT_Y + 24, &ui_font_std, t->artist);
    line(TEXT_Y + 40, &ui_font_std, t->album);
    char buf[64];
    if (media_count() > 1) {
        snprintf(buf, sizeof(buf), tr("%d of %d"), media_index() + 1, media_count());
        line(TEXT_Y + 60, &ui_font_small, buf);
    }
    snprintf(buf, sizeof(buf), "%s %s", tr("On:"), tr(aout_name(aout_current())));
    line(TEXT_Y + 74, &ui_font_small, buf);
    char a[16], b[16];
    mmss(media_pos_ms(), a, sizeof(a));
    uint32_t pos = media_pos_ms(), len = media_len_ms();
    b[0] = '-'; /* the time left, as the players of card apps show it */
    mmss(len > pos ? len - pos : 0, b + 1, sizeof(b) - 1);
    ui_text_draw(&ui_font_small, 8, POS_Y + 16, a, ui_role(UI_ROLE_TEXT));
    ui_text_draw(&ui_font_small, ui_fb_width() - 8 - ui_text_width(&ui_font_small, b), POS_Y + 16, b,
                 ui_role(UI_ROLE_TEXT));
}

static void redraw(void)
{
    sync();
    ui_form_draw(&s_form);
    os_set_timeout(media_playing() ? 1000 : -1);
}

static void np_start(void)
{
    s_form.track = -1;
    redraw();
}

static void go_back(void)
{
    os_switch_app(s_prev && s_prev != &nowplaying_app ? s_prev : os_home());
}

static void np_handle(const evt_t *e)
{
    if (e->type == EVT_NIL || e->type == EVT_REDRAW || (e->type == EVT_AOUT && e->ctl.id == AOUT_EV_CHANGED)) {
        redraw();
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_SCL_CHANGED && e->ctl.id == ID_POS) {
        media_seek((uint32_t)s_pos.value * 1000u);
        redraw();
        return;
    }
    if (e->type == EVT_SCL_CHANGED && e->ctl.id == ID_VOL) {
        cfg_set_int("voice.volume", s_vol.value); /* Settings > Sounds' volume too */
        media_volume_changed();
        return;
    }
    if (e->type == EVT_MENU && e->ctl.id == CMD_SOUNDS) {
        os_switch_app(&sounds_app); /* where the output is chosen */
        return;
    }
    if (e->type != EVT_CTL_SELECT) {
        return;
    }
    switch (e->ctl.id) {
    case ID_BACK:
        media_skip(-1);
        break;
    case ID_NEXT:
        media_skip(1);
        break;
    case ID_REW: {
        uint32_t pos = media_pos_ms();
        media_seek(pos > REW_MS ? pos - REW_MS : 0);
        break;
    }
    case ID_FWD: {
        uint32_t pos = media_pos_ms() + FWD_MS, len = media_len_ms();
        if (len && pos >= len) {
            media_skip(1); /* past the end: the next one */
        } else {
            media_seek(pos);
        }
        break;
    }
    case ID_PLAY:
        if (media_state() == MEDIA_PLAYING) {
            media_pause();
        } else if (!media_resume() && media_error()[0]) {
            ui_alert(UI_ALERT_INFO, "Now Playing", media_error(), "OK");
        }
        break;
    case ID_STOP:
        media_stop();
        break;
    case ID_DONE:
        go_back();
        return;
    case ID_OPEN: {
        const pkg_t *p = owner();
        if (p) {
            os_switch_app(&p->app);
        }
        return;
    }
    default:
        return;
    }
    redraw();
}

static void np_stop(void)
{
    cfg_save();
}

void nowplaying_open(void)
{
    if (os_current_app() != &nowplaying_app) {
        s_prev = os_current_app();
        os_switch_app(&nowplaying_app);
    }
}

const os_app_t nowplaying_app = {
    .name = "nowplaying",
    .title = "Now Playing",
    .start = np_start,
    .handle = np_handle,
    .stop = np_stop,
    .flags = OS_APP_HIDDEN,
};
