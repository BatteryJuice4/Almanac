#include "apps/apps.h"

#include <string.h>

#include "apps/address/address.h"
#include "apps/bluetooth/bluetooth.h"
#include "apps/desksync/desksync.h"
#include "apps/calc/calc.h"
#include "apps/calls/calls.h"
#include "apps/clock/clock.h"
#include "apps/datebook/datebook.h"
#include "apps/digitizer/digitizer.h"
#include "apps/hwtest/hwtest.h"
#include "apps/expense/expense.h"
#include "apps/gallery/gallery.h"
#include "apps/launcher/launcher.h"
#include "apps/find/find.h"
#include "apps/notify/notify_app.h"
#include "apps/nowplaying/nowplaying.h"
#include "apps/flashlight/flashlight.h"
#include "ui/phonebar.h"
#include "apps/store/store_app.h"
#include "apps/macros/macros.h"
#include "apps/mail/mailapp.h"
#include "apps/terminal/term.h"
#include "apps/memo/memo.h"
#include "apps/mesh/mesh.h"
#include "apps/messages/messages.h"
#include "apps/phone/phone.h"
#include "apps/phonesync/phonesync.h"
#include "apps/reader/reader.h"
#include "apps/sync/sync.h"
#include "apps/todo/todo.h"
#include "apps/trash/trash.h"
#include "apps/language/language.h"
#include "apps/words/words.h"
#include "apps/sounds/sounds_app.h"
#include "apps/parts/parts.h"
#include "apps/backup/backup_app.h"
#include "apps/update/update.h"
#include "apps/welcome/welcome.h"
#include "apps/help/help.h"
#include "apps/wifi/wifi.h"
#include "apps/worldclock/worldclock.h"
#include "apps/air/air.h"
#include "apps/weather/weather_app.h"
#include "apps/camera/cam_app.h"
#include "apps/gps/gps_app.h"
#include "apps/voice/voice_app.h"
#include "apps/thermal/thermal_app.h"
#include "apps/radio/radio_app.h"
#include "apps/photos/photos.h"
#include "apps/files/files.h"
#include "apps/settings/settings.h"
#include "apps/settings/set_pages.h"
#include "apps/sketch/sketch.h"
#include "apps/security/security.h"
#include "apps/ir/ir.h"
#include "apps/nfc/nfc.h"
#include "apps/testpattern/testpattern.h"
#include "lua/lua_rt.h"
#include "apps/transfer/transfer.h"
#include "os/remind.h"
#include "os/beam_app.h"
#include "os/native_rt.h"
#include "os/link.h"
#include "os/mail.h"
#include "os/mesh.h"
#include "os/cell.h"
#include "os/irbeam.h"
#include "os/nfcbeam.h"
#include "os/pkg.h"
#include "os/pkgzip.h"

/* Launcher order. Hidden apps (launcher, developer apps) are reachable by name only. */
const os_app_t *const apps_builtin[] = {
    &datebook_app, &address_app,  &todo_app,      &memo_app,      &calc_app,
    &clock_app,    &ir_app,       &nfc_app,       &mesh_app,      &calls_app, &messages_app, &mail_app,      &terminal_app,      &settings_app,  &security_app,
    &phone_app,    &sketch_app,   &worldclock_app, &weather_app, &air_app, &camera_app, &gps_app, &photos_app, &files_app, &transfer_app, &store_app, &macros_app, &trash_app, &voice_app, &radio_app, &thermal_app, &expense_app, &reader_app, &launcher_app, &gallery_app,   &find_app,      &notify_app,   &nowplaying_app, &flashlight_app, &testpattern_app,
    &sync_app,     &wifi_app,     &language_app, &words_app, &shortcuts_app, &sounds_app, &parts_app, &backup_app, &update_app, &bluetooth_app, &desksync_app, &phonesync_app, &display_app, &comfort_app, &closed_app, &voices_app, &speak_app, &datetime_app, &power_app, &battuse_app, &buttons_app, &about_app, &reset_app, &welcome_app, &digitizer_app, &hwtest_app,
};

const int apps_builtin_count = (int)(sizeof(apps_builtin) / sizeof(apps_builtin[0]));

const os_app_t *apps_find(const char *name)
{
    for (int i = 0; i < apps_builtin_count; i++) {
        if (strcmp(apps_builtin[i]->name, name) == 0) {
            return apps_builtin[i];
        }
    }
    const pkg_t *p = pkg_find(name);
    return p ? &p->app : NULL;
}

void apps_setup(void)
{
    os_set_home(&launcher_app);
    os_set_sync_app(&sync_app);
    link_set_sync_app(&phonesync_app);
    mesh_set_app(&mesh_app);
    cell_set_app(&messages_app);
    calls_setup();
    mail_set_app(&mail_app);
    os_bind_key(KEY_APP1, &datebook_app);
    os_bind_key(KEY_APP2, &address_app);
    os_bind_key(KEY_APP3, &todo_app);
    os_bind_key(KEY_APP4, &memo_app);
    os_bind_key(KEY_CALC, &calc_app);
    if (hal_keypad() == HAL_KEYPAD_PHONE) { /* three shortcut keys, and Call */
        os_bind_key(KEY_APP1, &messages_app);
        os_bind_key(KEY_APP2, &datebook_app);
        os_bind_key(KEY_APP3, &nowplaying_app);
        os_bind_key(KEY_APP4, NULL);
        os_bind_key(KEY_CALL, &calls_app);
        ui_phonebar_set_icons(launcher_phone_icons);
    }
    os_set_key_choice(set_key_choice); /* Settings > Buttons */
    lua_rt_init(); /* installed apps run on the Lua runtime */
    native_rt_init(); /* and native ones (pda_native.h) */
    pkg_set_scan_hook(pkgzip_install_dropped); /* .pda files copied to PDA/apps/ */
    pkg_scan();
    beam_register(BEAM_APP, &launcher_app, beam_app_store); /* card apps beamed in */
    clock_init(); /* re-arm the saved alarms */
    remind_init(); /* and card apps' reminders (after pkg_scan: their names) */
    datebook_init();
    datebook_find_setup(); /* Find lists matches in this order */
    address_find_setup();
    todo_find_setup();
    memo_find_setup();
    mail_find_setup();
    settings_find_setup();
    help_setup(); /* Help in every built-in app's menu */
    find_setup();
    os_set_quick_note(memo_quick_note); /* the pen held still in the writing area */
    notify_app_setup();
    memo_beam_setup();
    address_beam_setup();
    datebook_beam_setup();
    todo_beam_setup();
    expense_qr_setup();
    nfcbeam_start(); /* other Almanacs can beam here over NFC while the device is on */
    irbeam_start();  /* and over infrared */
}
