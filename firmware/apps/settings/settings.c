/*
 * settings — one list of everything that can be set, in groups, each row with what it is set
 * to now. A tap opens its page (apps of their own, hidden from the launcher: Wi-Fi, Sounds,
 * ... and set_pages.c's) or, for a single choice, asks at once. The line at the top finds a
 * setting by name, also in the settings pages of apps (os_app_t.settings, a card app's
 * manifest "settings": os/appset.h); the Find button finds them too (settings_find_setup).
 *
 * A new setting: give its page a row in k_rows[], and a line in k_subs[] with the words people
 * would look for. docs/decisions.md 2026-12-13.
 */
#include "apps/settings/settings.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "../assets/gen/seticons.h"
#include "apps/apps.h"
#include "apps/backup/backup_app.h"
#include "apps/update/update.h"
#include "apps/bluetooth/bluetooth.h"
#include "apps/desksync/desksync.h"
#include "apps/digitizer/digitizer.h"
#include "apps/icons.h"
#include "apps/language/language.h"
#include "apps/mail/mailapp.h"
#include "apps/notify/notify_app.h"
#include "apps/parts/parts.h"
#include "apps/reader/reader.h"
#include "apps/security/security.h"
#include "apps/settings/set_pages.h"
#include "apps/sounds/sounds_app.h"
#include "apps/weather/weather_app.h"
#include "os/screenrd.h"
#include "os/glance.h"
#include "apps/welcome/welcome.h"
#include "apps/wifi/wifi.h"
#include "apps/words/words.h"
#include "hal.h"
#include "os/air.h"
#include "os/alarm.h"
#include "os/appset.h"
#include "os/backup.h"
#include "os/battery.h"
#include "os/bt.h"
#include "os/cfg.h"
#include "os/speech.h"
#include "os/fwupd.h"
#include "os/dt.h"
#include "os/find.h"
#include "os/lang.h"
#include "os/linknet.h"
#include "os/lock.h"
#include "os/notify.h"
#include "os/pkg.h"
#include "os/priv.h"
#include "os/sounds.h"
#include "os/tz.h"
#include "os/words.h"
#include "pda.h"
#include "os/tr.h"
#include "ui/fb.h"
#include "ui/form.h"
#include "ui/form_more.h"
#include "ui/theme.h"
#include "ui/utf8.h"

/* ---- What each row says --------------------------------------------------------------- */

#define VALUE_MAX 40

static void v_wifi(char *out, int cap)
{
    char ssid[HAL_WIFI_SSID_MAX + 1];
    int st = hal_wifi_state();
    if (st == HAL_WIFI_CONNECTED && hal_wifi_ssid(ssid, sizeof(ssid))) {
        snprintf(out, (size_t)cap, "%s", ssid);
    } else {
        snprintf(out, (size_t)cap, "%s", st == HAL_WIFI_OFF ? tr("Off") : tr("Not connected"));
    }
}

static void v_bt(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s", hal_bt_state() == HAL_BT_OFF ? tr("Off") : tr("On"));
}

static void v_desksync(char *out, int cap)
{
    char who[LINKNET_NAME];
    if (linknet_connected(who, sizeof(who))) {
        snprintf(out, (size_t)cap, "%s", who);
    } else {
        snprintf(out, (size_t)cap, "%s", linknet_enabled() ? tr("On") : tr("Off"));
    }
}

static void v_nfc(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s",
             cfg_get_bool("nfc.wake", false) ? tr("Wake on tap") : tr("Off"));
}

static void v_air(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s", air_on() ? tr("On") : tr("Off"));
}

static void v_display(char *out, int cap)
{
    bool large = ui_text_large();
    if (!hal_lcd_info()->color) {
        snprintf(out, (size_t)cap, "%s", large ? tr("Large text") : tr("Normal text"));
    } else {
        snprintf(out, (size_t)cap, "%s%s", ui_theme_is_color() ? tr("Color") : tr("Mono"),
                 large ? tr(", large text") : "");
    }
}

static void v_closed(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s%s", cfg_get_bool("lid.sleep", true) ? tr("Sleep") : tr("Doze"),
             cfg_get_bool("lid.screen", true) ? "" : tr(", small screen off"));
}

static bool has_lid(void)
{
    int w, h;
    return hal_lid_info(&w, &h);
}

static void v_comfort(char *out, int cap)
{
    const char *on[4];
    int n = 0;
    if (ui_bold_text()) {
        on[n++] = tr("bold text");
    }
    if (ui_big_taps()) {
        on[n++] = tr("larger buttons");
    }
    if (ui_left_handed()) {
        on[n++] = tr("left-handed");
    }
    if (screenrd_on()) {
        on[n++] = tr("screen reader");
    }
    if (n == 0) {
        snprintf(out, (size_t)cap, "%s", tr("Default"));
        return;
    }
    int k = snprintf(out, (size_t)cap, "%s", on[0]);
    for (int i = 1; i < n && k < cap; i++) {
        k += snprintf(out + k, (size_t)(cap - k), ", %s", on[i]);
    }
    if (out[0] >= 'a' && out[0] <= 'z') {
        out[0] = (char)(out[0] - 'a' + 'A'); /* "Bold text, left-handed" */
    }
}

/* The reading voice: the one chosen, else the user's language's; "None" with no voice. */
static void v_voices(char *out, int cap)
{
    const char *have[SPEECH_VOICES];
    int n = speech_voices(have, SPEECH_VOICES);
    const char *chosen = cfg_get_str("reader.voice", ""), *v = NULL;
    for (int i = 0; i < n; i++) {
        v = !strcmp(have[i], chosen) ? have[i] : v;
    }
    v = v ? v : speech_voice_for_user();
    snprintf(out, (size_t)cap, "%s", v ? tr(speech_voice_name(v)) : tr("None"));
}

static void v_sounds(char *out, int cap)
{
    static const char *const mode[] = {"Off", "Vibrate", "Sound", "Both"};
    int have = snd_have(), m = snd_mode() & have, from, to;
    if (!have) {
        snprintf(out, (size_t)cap, "%s", tr("Not available"));
    } else if (snd_dnd_now()) {
        snprintf(out, (size_t)cap, "%s", tr("Do Not Disturb"));
    } else {
        const char *s = m == (SND_SOUND | SND_SHAKE) ? mode[3]
                        : m == SND_SOUND             ? mode[2]
                        : m == SND_SHAKE             ? mode[1]
                                                     : mode[0];
        snprintf(out, (size_t)cap, "%s%s", tr(s), m && snd_quiet(&from, &to) ? tr(", Do Not Disturb at times") : "");
    }
}

static void v_snooze(char *out, int cap)
{
    alarm_snooze_name(alarm_snooze_min(), out, cap);
}

static void o_snooze(void)
{
    int m = alarm_choose_snooze("Snooze", alarm_snooze_min());
    if (m) {
        cfg_set_int("alarm.snooze", m);
        cfg_save();
    }
}

static void v_notify(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s", notify_clear_on_open() ? tr("Clear when opened") : tr("Keep"));
}

static void v_tz(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s", tz_device_chosen() ? tz_zones[tz_device_index()].name : tr("Not set"));
}

static void v_dates(char *out, int cap)
{
    dt_t t;
    char d[16], tm[16];
    dt_from_secs(tz_now(), &t);
    dt_format_date_short(t.year, t.month, t.day, d, sizeof(d));
    dt_format_time(t.hour, t.min, tm, sizeof(tm));
    snprintf(out, (size_t)cap, dt_order() == DT_ISO ? "%s" : "%s, %s", d, tm); /* what fits */
}

static void v_lang(char *out, int cap)
{
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    int n = lang_user(tags);
    const lang_info_t *l = n > 0 ? lang_info(tags[0]) : NULL;
    snprintf(out, (size_t)cap, "%s", l ? l->name : "English");
}

static void v_words(char *out, int cap)
{
    unsigned w = words_settings();
    snprintf(out, (size_t)cap, "%s",
             (w & WORDS_SUGGEST) && (w & WORDS_CORRECT) ? tr("Suggest, correct")
             : w & WORDS_SUGGEST                        ? tr("Suggest")
             : w & WORDS_CORRECT                        ? tr("Correct")
                                                        : tr("Off"));
}

static void v_power(char *out, int cap)
{
    int pct = battery_percent();
    int min = (int)cfg_get_int("power.auto_off", OS_AUTO_OFF_DEFAULT) / 60;
    char lvl[16] = "";
    if (pct >= 0) {
        snprintf(lvl, sizeof(lvl), "%d%%, ", pct);
    }
    snprintf(out, (size_t)cap, tr("%soff after %d min"), lvl, min);
}

static void v_buttons(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s", set_keys_changed() ? tr("Custom") : tr("Default"));
}

static void v_lock(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s",
             !priv_has_password() ? tr("None")
             : lock_enabled()     ? tr("Password")
                                  : tr("Private records only"));
}

static void v_backup(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s", backup_enabled() ? tr("Every night") : tr("Off"));
}

static void v_update(char *out, int cap)
{
    fwupd_state_t st = fwupd_state();
    snprintf(out, (size_t)cap, "%s",
             st == FWUPD_AVAILABLE                                ? tr("New version")
             : st == FWUPD_DOWNLOADING || st == FWUPD_WRITING     ? tr("Installing")
             : st == FWUPD_READY                                  ? tr("Restart to update")
             : !fwupd_supported()                                 ? tr("USB only")
                                                                  : "");
}

/* ---- Single choices, asked at once ---------------------------------------------------- */

static void o_nfc(void)
{
    static const char *const items[] = {"Don't wake on NFC tap", "Wake on NFC tap"};
    int k = ui_choose("NFC", items, 2, cfg_get_bool("nfc.wake", false) ? 1 : 0);
    if (k >= 0) {
        cfg_set_bool("nfc.wake", k == 1); /* saved when Settings stops */
    }
}

/* Glance cards (os/glance.h): off by default, as some people find them too busy. */
static void v_glance(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s", glance_on() ? tr("On") : tr("Off"));
}

static void o_glance(void)
{
    static const char *const items[] = {"Off", "Shown in the launcher and Today"};
    int k = ui_choose("Glance Cards", items, 2, glance_on() ? 1 : 0);
    if (k >= 0) {
        glance_set_on(k == 1); /* saved when Settings stops */
    }
}

static void o_air(void)
{
    air_set(!air_on()); /* EVT_NOTIFY draws the row again */
}

static uint8_t s_tz_row[96];

static int tz_fill(void *ctx, const char *text, const char **items, int max, bool *more)
{
    (void)ctx;
    int n = 0;
    for (int i = 0; i < tz_zone_count; i++) {
        char both[80]; /* "London Europe/London": the region is found too */
        snprintf(both, sizeof(both), "%s %s", tz_zones[i].name, tz_zones[i].id);
        if (!ui_find_words(both, text)) {
            continue;
        }
        if (n == max) {
            *more = true;
            break;
        }
        s_tz_row[n] = (uint8_t)i;
        items[n++] = tz_zones[i].name;
    }
    return n;
}

void settings_pick_zone(void)
{
    static const char *items[96];
    char typed[24] = "";
    int k = ui_choose_find("Time Zone", "Search for a city", items, 96, tz_fill, NULL, NULL, typed,
                           sizeof(typed));
    if (k >= 0) {
        tz_set_device(s_tz_row[k]);
        alarm_rearm_all(); /* every alarm's UTC time moves */
    }
}

/* ---- The list ------------------------------------------------------------------------- */

typedef struct {
    int8_t icon;   /* SETI_*, or -1 - PDA_ICON_* */
    const char *name;
    void (*value)(char *out, int cap);
    const os_app_t *app; /* its page, or */
    void (*open)(void);  /* what a tap does */
    bool (*shown)(void);
    const char *words; /* what else people may look for */
} row_t;

#define SYS(i) ((int8_t)(-1 - (i)))

static bool has_pen(void)
{
    return hal_keypad() != HAL_KEYPAD_PHONE;
}

static const row_t k_rows[] = {
    {0, "Connections", NULL, NULL, NULL, NULL, NULL},
    {SYS(PDA_ICON_WIFI), "Wi-Fi", v_wifi, &wifi_app, NULL, NULL, "network internet wireless"},
    {SETI_LINK, "Bluetooth", v_bt, &bluetooth_app, NULL, NULL, "wireless phone"},
    {SETI_LAPTOP, "Desktop Sync", v_desksync, &desksync_app, NULL, NULL,
     "computer pc laptop mac windows linux wifi sync pair"},
    {SETI_TAP, "NFC", v_nfc, NULL, o_nfc, hal_nfc_present, "tag tap wake"},
    {SETI_PLANE, "Airplane Mode", v_air, NULL, o_air, NULL, "flight plane radios offline"},
    {0, "Screen and Sound", NULL, NULL, NULL, NULL, NULL},
    {SETI_SUN, "Display", v_display, &display_app, NULL, NULL, "screen look theme font"},
    {SETI_COMFORT, "Comfort", v_comfort, &comfort_app, NULL, NULL,
     "accessibility bold larger buttons left-handed easier"},
    {SETI_SPEAKER, "Sounds", v_sounds, &sounds_app, NULL, NULL, "volume buzzer noise"},
    {SETI_SPEECH, "Voices", v_voices, &voices_app, NULL, NULL, "read aloud speech tts text to speech reader"},
    {SYS(PDA_ICON_CLOCK), "Snooze", v_snooze, NULL, o_snooze, NULL, "alarm later again minutes"},
    {SYS(PDA_ICON_ALARM), "Notifications", v_notify, NULL, notify_app_open_settings, NULL,
     "bell alerts news"},
    {0, "Time and Language", NULL, NULL, NULL, NULL, NULL},
    {SETI_GLOBE, "Time Zone", v_tz, NULL, settings_pick_zone, NULL, "city region daylight summer time"},
    {SYS(PDA_ICON_CLOCK), "Date and Time", v_dates, &datetime_app, NULL, NULL, "clock format"},
    {SETI_SPEECH, "Language", v_lang, &language_app, NULL, NULL, "translate"},
    {SETI_PENCIL, "Words", v_words, &words_app, NULL, NULL, "typing writing dictionary"},
    {0, "Device", NULL, NULL, NULL, NULL, NULL},
    {SYS(PDA_ICON_BATTERY), "Power", v_power, &power_app, NULL, NULL, "battery energy charge"},
    {SETI_FLIP, "When Closed", v_closed, &closed_app, NULL, has_lid,
     "lid flip sleep doze small outer screen side key standby flashlight torch"},
    {SETI_BUTTONS, "Buttons", v_buttons, &buttons_app, NULL, NULL, "keys"},
    {SYS(PDA_ICON_LOCK), "Security", v_lock, &security_app, NULL, NULL, "password private lock"},
    {SETI_TARGET, "Touch Screen", NULL, &digitizer_app, NULL, has_pen, "digitizer calibrate pen stylus"},
    {SETI_CHIP, "Parts", NULL, &parts_app, NULL, NULL, "module built in hardware"},
    {SETI_BACKUP, "Backup", v_backup, &backup_app, NULL, NULL, "copy restore save"},
    {0, "Apps and System", NULL, NULL, NULL, NULL, NULL},
    {SETI_APPS, "App Settings", NULL, NULL, settings_apps_dialog, NULL, "preferences"},
    {SETI_APPS, "Glance Cards", v_glance, NULL, o_glance, NULL, "summary today launcher widgets cards"},
    {SETI_UNDO, "Reset", NULL, &reset_app, NULL, NULL, "defaults factory restart safe mode"},
    {SYS(PDA_ICON_INFO), "About", NULL, &about_app, NULL, NULL, "version almanac license"},
    {SETI_UPDATE, "Software Update", v_update, &update_app, NULL, NULL,
     "firmware upgrade new version install"},
};
#define ROWS ((int)(sizeof(k_rows) / sizeof(k_rows[0])))

/* Settings inside a page, for the search. */
typedef struct {
    const char *name;
    const void *page; /* the row's app, or a built-in app's settings page */
    const char *words;
    bool (*shown)(void);
} sub_t;

static bool has_lid_light(void)
{
    return hal_lid_light_present();
}

static const sub_t k_subs[] = {
    {"Saved Networks", &wifi_app, "forget"},
    {"Check for updates weekly", &update_app, "automatic check firmware"},
    {"Install from SD Card", &update_app, "firmware file fwu"},
    {"Wireless Keyboard", &bluetooth_app, "typing pair"},
    {"Phone Link", &bluetooth_app, "sync pair"},
    {"Speaker Volume", &sounds_app, "loud voice"},
    {"Reading Voice", &voices_app, "read aloud speech language download"},
    {"Reading Speed", &voices_app, "read aloud speech slow fast"},
    {"Microphone", &sounds_app, "recording level voice"},
    {"Sound Output", &sounds_app, "headphones speaker earbuds jack audio"},
    {"Bluetooth Headphones", &bluetooth_app, "earbuds speaker audio pair a2dp"},
    {"Large Text", &display_app, "font size bigger reading"},
    {"Bold Text", &comfort_app, "heavier font letters"},
    {"Screen Reader", &comfort_app, "accessibility blind talkback voice read aloud speech"},
    {"Speak Aloud", &speak_app, "say time announce messages texts mail email alarms reminders voice"},
    {"Larger Buttons", &comfort_app, "taps bigger check boxes", has_pen},
    {"Left-Handed", &comfort_app, "scroll bars left hand", has_pen},
    {"Do Not Disturb", &sounds_app, "quiet silent mute"},
    {"Quiet Hours", &sounds_app, "night silent mute"},
    {"Vibration", &sounds_app, "shake"},
    {"Touch sounds", &sounds_app, "click"},
    {"24-Hour Clock", &datetime_app, "am pm"},
    {"Date Style", &datetime_app, "format order day month"},
    {"First Day of Week", &datetime_app, "calendar sunday monday"},
    {"Set Clock", &datetime_app, "time"},
    {"Word Suggestions", &words_app, "complete"},
    {"Autocorrect", &words_app, "autocorrect"},
    {"Text Shortcuts", &shortcuts_app, "abbreviations phrases expand"},
    {"Small Screen", &closed_app, "lid outer clock", has_lid},
    {"Flashlight Brightness", &closed_app, "torch light", has_lid},
    {"Lid Light", &closed_app, "front light outer screen dark night", has_lid_light},
    {"Open a module's app on waking", &parts_app, "expansion module wake turn on open app"},
    {"Battery History", &power_app, "chart"},
    {"Auto-off", &power_app, "sleep timeout minutes"},
    {"Wake While Off", &power_app, "background wake"},
    {"Password", &security_app, ""},
    {"Private Records", &security_app, "hide mask"},
    {"Lock on Startup", &security_app, ""},
    {"Battery in the Title Row", &power_app, "percent percentage level"},
    {"Fingerprints", &security_app, "finger"},
    {"Card Space", &about_app, "free storage memory"},
    {"Check for Mail", &mail_app, "email sync timer"},
    {"Mail Accounts", &mail_app, "email signature"},
    {"Welcome", &welcome_app, "first start tour introduction"},
    {"Weather Service", &weather_app, "forecast"},
    {"Select words with the arrow keys", &reader_app, "reader books reading japanese word keys keypad cursor"},
    {"Weather Alerts", &weather_app, "warning storm"},
    {"Temperature Units", &weather_app, "celsius fahrenheit"},
};
#define SUBS ((int)(sizeof(k_subs) / sizeof(k_subs[0])))

/* What a tap or a match stands for: one number, so the Find button can keep it. */
#define REF_SUB 256
#define REF_PKG 1024 /* + the package's place in os/pkg.h's list */

typedef struct {
    int16_t ref;
    int8_t icon;
    char name[APPSET_LABEL_MAX + 1];
    char page[24];
} hit_t;

#define HITS  60
#define CARDS 256 /* settings of card apps the search knows */

typedef struct {
    int16_t pkg;
    char label[APPSET_LABEL_MAX + 1];
} card_t;

static hit_t *s_hits; /* app heap, all three */
static card_t *s_cards;
static int s_ncards;
static bool s_cards_read;

static char s_find[32];
static int s_shown[ROWS]; /* the rows of k_rows[] there are here */
static const char *s_items[HITS > ROWS ? HITS : ROWS];
static int s_n;
static int s_top; /* where the list was, for coming back from a page */
static int s_go = -1; /* from the Find button: what to open */

static const row_t *row_of(const void *page)
{
    for (int i = 0; i < ROWS; i++) {
        if (k_rows[i].app == page && page) {
            return &k_rows[i];
        }
    }
    return NULL;
}

/* The card apps' settings by name: read once, when something is looked for. */
static void read_cards(void)
{
    if (s_cards_read) {
        return;
    }
    s_cards_read = true;
    s_ncards = 0;
    s_cards = os_app_alloc_raw(CARDS * sizeof(card_t));
    if (!s_cards) {
        return;
    }
    pkg_refresh();
    for (int p = 0; p < pkg_count(); p++) {
        const pkg_t *k = pkg_get(p);
        int n = 0;
        const appset_item_t *it = k->info.has_settings ? appset_items(k->info.id, &n) : NULL;
        for (int i = 0; it && i < n && s_ncards < CARDS; i++) {
            if (it[i].kind != APPSET_HEADING) {
                s_cards[s_ncards].pkg = (int16_t)p;
                snprintf(s_cards[s_ncards++].label, sizeof(s_cards[0].label), "%s", it[i].label);
            }
        }
    }
}

static int add_hit(hit_t *out, int n, int max, int ref, int icon, const char *name, const char *page)
{
    if (n < max) {
        out[n].ref = (int16_t)ref;
        out[n].icon = (int8_t)icon;
        snprintf(out[n].name, sizeof(out[n].name), "%s", tr_fixed(name));
        snprintf(out[n].page, sizeof(out[n].page), "%.23s", tr_fixed(page));
        n++;
    }
    return n;
}

/* A setting matches by its name, or by another word for it ("email"). */
static bool matches(const char *text, const char *name, const char *words)
{
    char all[160]; /* by its English name too */
    snprintf(all, sizeof(all), "%s %s %s", tr(name), name, words ? words : "");
    return ui_find_words(all, text);
}

static int search(const char *text, hit_t *out, int max)
{
    int n = 0;
    for (int i = 0; i < ROWS; i++) {
        const row_t *r = &k_rows[i];
        if ((r->app || r->open) && (!r->shown || r->shown()) && matches(text, r->name, r->words)) {
            n = add_hit(out, n, max, i, r->icon, r->name, "");
        }
    }
    for (int i = 0; i < SUBS; i++) {
        if ((!k_subs[i].shown || k_subs[i].shown()) && matches(text, k_subs[i].name, k_subs[i].words)) {
            const row_t *r = row_of(k_subs[i].page);
            const os_app_t *a = k_subs[i].page;
            n = add_hit(out, n, max, REF_SUB + i, r ? r->icon : SETI_APPS, k_subs[i].name,
                        r ? r->name : a->title);
        }
    }
    read_cards();
    int last = -1;
    for (int i = 0; i < s_ncards; i++) {
        const pkg_t *p = pkg_get(s_cards[i].pkg);
        if (p && s_cards[i].pkg != last && ui_find_words(p->app.title, text)) {
            last = s_cards[i].pkg; /* the app itself, once */
            n = add_hit(out, n, max, REF_PKG + last, SETI_APPS, p->app.title, "App Settings");
        }
        if (p && ui_find_words(s_cards[i].label, text)) {
            n = add_hit(out, n, max, REF_PKG + s_cards[i].pkg, SETI_APPS, s_cards[i].label,
                        p->app.title);
        }
    }
    return n;
}

static void draw_row(int i, ui_rect_t r, bool sel);
static bool is_heading(int i);
static ui_list_t s_list = {s_items, 0, -1, 0, draw_row, NULL, is_heading};
static ui_field_t s_field = {.buf = s_find, .cap = sizeof(s_find), .editable = true,
                             .hint = "Find a setting", .no_words = true};

enum { ID_FIND = 1, ID_LIST, ID_NONE };
#define LIST_Y 37

static ui_widget_t s_w[] = {
    {ID_FIND, UI_FIELD, 0, {6, 18, 228, 17}, NULL, NULL, 0, &s_field, UI_A_WIDE, UI_S_FIELD_SEARCH},
    /* Its frame is off the screen but for the line above it. */
    {ID_LIST, UI_LIST, 0, {-1, LIST_Y, 242, 203}, NULL, NULL, 0, &s_list, UI_A_FILL,
     UI_S_LIST_ICONS},
    {ID_NONE, UI_LABEL, UI_F_CENTER | UI_F_HIDDEN, {4, 100, 232, 15}, "No such setting.", NULL, 0,
     NULL, UI_A_WIDE},
};
static ui_form_t s_form = {.title = "Settings", .widgets = s_w, .count = 3};

static void draw_icon(int icon, int x, int y, ui_color_t c)
{
    if (icon < 0) {
        ui_draw_sysicon(-1 - icon, x, y, 1, c);
    } else {
        ui_fb_bitmap(x, y, k_seticons[icon], 16, 16, 2, c);
    }
}

/* A group's name between the rows. */
static bool is_heading(int i)
{
    return !s_find[0] && i < s_n && !k_rows[s_shown[i]].app && !k_rows[s_shown[i]].open;
}

static void draw_row(int i, ui_rect_t r, bool sel)
{
    bool found = s_find[0] != '\0';
    if (i < 0 || i >= s_n) {
        return;
    }
    const row_t *row = found ? NULL : &k_rows[s_shown[i]];
    ui_color_t c = ui_role(sel ? UI_ROLE_SELECT_TEXT : UI_ROLE_TEXT);
    if (row && is_heading(i)) { /* a group's heading */
        ui_fb_fill_rect(r.x, r.y, r.w, r.h, ui_role(UI_ROLE_FORM_BG));
        c = ui_role(UI_ROLE_TEXT);
        ui_text_draw(&ui_font_bold, r.x + 6, r.y + r.h - ui_font_bold.line_height - 1, row->name, c);
        ui_fb_hline(r.x + 4, r.y + r.h - 1, r.w - 8, c);
        return;
    }
    char value[VALUE_MAX] = "";
    if (row && row->value) {
        row->value(value, sizeof(value));
    }
    const char *name = row ? row->name : s_hits[i].name;
    const char *right = row ? value : s_hits[i].page;
    const ui_font_t *fs = &ui_font_small;
    draw_icon(row ? row->icon : s_hits[i].icon, r.x + 6, r.y + (r.h - 16) / 2, c);
    int x = r.x + 28, end = r.x + r.w - 24;
    int nw = ui_text_width(&ui_font_std, name), vw = ui_text_width(fs, right);
    int room = end - x - 8;
    vw = vw > room - nw ? (room - nw > room / 3 ? room - nw : room / 3) : vw;
    ui_text_draw_trunc(&ui_font_std, x, ui_text_center_y(&ui_font_std, r.y, r.h), name, room - vw, c);
    ui_text_draw_trunc(fs, end - vw, ui_text_center_y(fs, r.y, r.h), right, vw, c);
    ui_draw_arrow_right(r.x + r.w - 20, r.y + r.h / 2 - 3, 7, c);
}

static void fill(void)
{
    bool found = s_find[0] != '\0';
    s_n = 0;
    if (found) {
        s_n = s_hits ? search(s_find, s_hits, HITS) : 0;
        for (int i = 0; i < s_n; i++) {
            s_items[i] = s_hits[i].name;
        }
    } else {
        for (int i = 0; i < ROWS; i++) {
            if (!k_rows[i].shown || k_rows[i].shown()) {
                s_items[s_n] = k_rows[i].name;
                s_shown[s_n++] = i;
            }
        }
    }
    s_list.count = (int16_t)s_n;
    s_list.sel = -1;
    s_w[2].flags = (uint8_t)(UI_F_CENTER | (found && !s_n ? 0 : UI_F_HIDDEN));
}

static void open_pkg(int p)
{
    const pkg_t *k = pkg_get(p);
    if (k) {
        appset_dialog(k->info.id, k->app.title);
    }
}

static void open_ref(int ref)
{
    if (ref >= REF_PKG) {
        open_pkg(ref - REF_PKG);
    } else if (ref >= REF_SUB) {
        const os_app_t *a = k_subs[ref - REF_SUB].page;
        if (a->settings) {
            a->settings();
        } else {
            os_switch_app(a);
        }
    } else if (k_rows[ref].app) {
        os_switch_app(k_rows[ref].app);
    } else if (k_rows[ref].open) {
        k_rows[ref].open();
    }
}

/* ---- App Settings --------------------------------------------------------------------- */

#define APPS_MAX 64

typedef struct {
    const os_app_t *app; /* built in, with app->settings */
    const pkg_t *pkg;    /* or a card app with a page in its manifest */
} app_page_t;

static int collect(app_page_t *out, const char **titles)
{
    int n = 0;
    for (int i = 0; i < apps_builtin_count && n < APPS_MAX; i++) {
        const os_app_t *a = apps_builtin[i];
        if (a->settings && !(a->flags & OS_APP_HIDDEN)) {
            out[n++] = (app_page_t){a, NULL};
        }
    }
    pkg_refresh();
    for (int i = 0; i < pkg_count() && n < APPS_MAX; i++) {
        const pkg_t *p = pkg_get(i);
        if (p->info.has_settings) {
            out[n++] = (app_page_t){&p->app, p};
        }
    }
    /* A-Z, as people look for a name */
    for (int i = 1; i < n; i++) {
        for (int k = i; k > 0 && strcmp(out[k - 1].app->title, out[k].app->title) > 0; k--) {
            app_page_t t = out[k];
            out[k] = out[k - 1];
            out[k - 1] = t;
        }
    }
    for (int i = 0; i < n; i++) {
        titles[i] = out[i].app->title;
    }
    return n;
}

static void open_page(const app_page_t *p)
{
    if (p->pkg) {
        appset_dialog(p->pkg->info.id, p->app->title);
    } else {
        p->app->settings();
    }
}

void settings_apps_dialog(void)
{
    enum { A_LIST = 1, A_EMPTY, A_DONE };
    static app_page_t pages[APPS_MAX];
    static const char *titles[APPS_MAX];
    static ui_list_t list = {titles, 0, -1, 0, NULL};
    static ui_widget_t w[] = {
        {A_LIST, UI_LIST, 0, {4, 20, 232, 196}, NULL, NULL, 0, &list, UI_A_FILL},
        {A_EMPTY, UI_LABEL, UI_F_CENTER, {4, 100, 232, 15}, "No apps have settings.", NULL, 0,
         NULL, UI_A_WIDE},
        {A_DONE, UI_BUTTON, 0, {4, 222, 50, 16}, "Done", NULL, 0, NULL, UI_A_BOTTOM},
    };
    ui_form_t f = {.title = "App Settings", .widgets = w, .count = 3};
    list.count = (int16_t)collect(pages, titles);
    list.sel = -1;
    list.top = 0;
    w[0].flags = list.count ? 0 : UI_F_HIDDEN;
    w[1].flags = (uint8_t)(UI_F_CENTER | (list.count ? UI_F_HIDDEN : 0));
    f.track = -1;
    ui_form_draw(&f);
    evt_t e;
    while (ui_modal_get(&e, -1)) {
        if (e.type == EVT_REDRAW) {
            ui_form_draw(&f);
            continue;
        }
        if (ui_form_handle(&f, &e)) {
            continue;
        }
        if (e.type == EVT_LST_SELECT && e.ctl.id == A_LIST && e.ctl.value >= 0 &&
            e.ctl.value < list.count) {
            open_page(&pages[e.ctl.value]);
            list.sel = -1;
            ui_form_draw(&f);
        } else if ((e.type == EVT_CTL_SELECT && e.ctl.id == A_DONE) ||
                   (e.type == EVT_KEY_DOWN && e.key.code == KEY_HOME)) {
            break;
        }
    }
    ui_form_closed(&f);
    evt_post_simple(EVT_REDRAW);
}

/* ---- The Find button ------------------------------------------------------------------ */

static void find_search(const char *text, find_hit_fn hit, void *ctx)
{
    if (utf8_count(text, (int)strlen(text)) < 3) {
        return; /* "a" is in nearly every setting: the user's records matter more */
    }
    hit_t *h = os_app_alloc_raw(HITS * sizeof(hit_t));
    s_cards_read = false;
    int n = h ? search(text, h, HITS) : 0;
    for (int i = 0; i < n; i++) {
        char label[64];
        snprintf(label, sizeof(label), h[i].page[0] ? "%s (%s)" : "%s", h[i].name, h[i].page);
        if (!hit(ctx, label, h[i].ref)) {
            break;
        }
    }
    s_cards = NULL; /* Find lets the memory go */
    s_cards_read = false;
}

static void find_open(int ref)
{
    s_go = ref;
}

void settings_find_setup(void)
{
    static const find_source_t src = {"Settings", &settings_app, find_search, find_open};
    find_register(&src);
}

/* ---- The app -------------------------------------------------------------------------- */

static void redraw(void)
{
    ui_form_draw(&s_form);
}

static const os_app_t *s_direct; /* the page opened from the launcher's quick buttons */

void settings_open_direct(const os_app_t *page)
{
    s_direct = page;
    os_switch_app(page);
}

void settings_page_done(void)
{
    const os_app_t *back = s_direct && s_direct == os_current_app() ? os_home() : &settings_app;
    s_direct = NULL;
    os_switch_app(back);
}

static void settings_start(void)
{
    s_direct = NULL;
    s_hits = os_app_alloc_raw(HITS * sizeof(hit_t));
    s_cards = NULL;
    s_cards_read = false;
    s_find[0] = '\0';
    s_field.len = s_field.cursor = s_field.sel_start = s_field.sel_end = 0;
    s_form.track = -1;
    s_form.focus = ID_FIND; /* writing looks for a setting */
    fill();
    s_list.top = (int16_t)s_top;
    redraw();
    if (s_go >= 0) {
        os_set_timeout(0); /* from the Find button: open it once this has started */
    }
}

static void settings_stop(void)
{
    if (!s_find[0]) {
        s_top = s_list.top;
    }
    s_hits = NULL;
    s_cards = NULL;
}

static void settings_handle(const evt_t *e)
{
    if (e->type == EVT_NIL && s_go >= 0) {
        int ref = s_go;
        s_go = -1;
        open_ref(ref);
        return;
    }
    if (e->type == EVT_REDRAW) {
        redraw();
        return;
    }
    if (e->type == EVT_BT || e->type == EVT_WIFI || e->type == EVT_POWER ||
        e->type == EVT_FEATURE || e->type == EVT_NOTIFY) { /* the rows say what is so now */
        ui_form_draw_widget(&s_form, ID_LIST);
        return;
    }
    if (ui_form_handle(&s_form, e)) {
        return;
    }
    if (e->type == EVT_FLD_CHANGED && e->ctl.id == ID_FIND) {
        if (s_list.top) {
            s_list.top = 0;
        }
        fill();
        ui_form_draw_widget(&s_form, ID_LIST);
        ui_form_draw_widget(&s_form, ID_NONE);
    } else if (e->type == EVT_KEY_DOWN && (e->key.code == KEY_UP || e->key.code == KEY_DOWN)) {
        ui_list_scroll(&s_w[1], e->key.code == KEY_UP ? -1 : 1);
    } else if (e->type == EVT_LST_SELECT && e->ctl.value >= 0 && e->ctl.value < s_n) {
        int ref = s_find[0] ? s_hits[e->ctl.value].ref : s_shown[e->ctl.value];
        s_list.sel = -1;
        open_ref(ref);
        ui_form_draw_widget(&s_form, ID_LIST); /* what it is set to may have changed */
    }
}

const os_app_t settings_app = {
    .name = "settings",
    .title = "Settings",
    .start = settings_start,
    .handle = settings_handle,
    .stop = settings_stop,
    .draw_icon = icon_settings,
    .categories = PDA_CAT_SYSTEM,
};
