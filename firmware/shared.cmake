# Code shared by the firmware and the simulator (os/, ui/, apps/, later lua/).
# It must only include hal.h, never Pico SDK or SDL headers.
#
# Include this file, then link the PDA_SHARED_SOURCES into a target and add
# PDA_SHARED_INCLUDE_DIRS to its include path.

set(PDA_FIRMWARE_DIR ${CMAKE_CURRENT_LIST_DIR})
get_filename_component(PDA_ROOT_DIR ${PDA_FIRMWARE_DIR}/.. ABSOLUTE)

set(PDA_SHARED_SOURCES
    ${PDA_FIRMWARE_DIR}/os/evt.c
    ${PDA_FIRMWARE_DIR}/os/beam.c
    ${PDA_FIRMWARE_DIR}/os/bt.c
    ${PDA_FIRMWARE_DIR}/os/hidkey.c
    ${PDA_FIRMWARE_DIR}/os/keypad.c
    ${PDA_FIRMWARE_DIR}/os/lid.c
    ${PDA_FIRMWARE_DIR}/os/torch.c
    ${PDA_FIRMWARE_DIR}/os/vt.c
    ${PDA_FIRMWARE_DIR}/os/telnet.c
    ${PDA_FIRMWARE_DIR}/os/link.c
    ${PDA_FIRMWARE_DIR}/os/crc32.c
    ${PDA_FIRMWARE_DIR}/os/inflate.c
    ${PDA_FIRMWARE_DIR}/os/zip.c
    ${PDA_FIRMWARE_DIR}/os/qr.c
    ${PDA_FIRMWARE_DIR}/os/qrenc.c
    ${PDA_FIRMWARE_DIR}/os/png.c
    ${PDA_FIRMWARE_DIR}/os/image.c
    ${PDA_FIRMWARE_DIR}/os/qr_act.c
    ${PDA_FIRMWARE_DIR}/os/dbindex.c
    ${PDA_FIRMWARE_DIR}/os/ndef.c
    ${PDA_FIRMWARE_DIR}/os/nfc_tag.c
    ${PDA_FIRMWARE_DIR}/os/nfc_emu.c
    ${PDA_FIRMWARE_DIR}/os/nfc_read.c
    ${PDA_FIRMWARE_DIR}/os/nfc_file.c
    ${PDA_FIRMWARE_DIR}/os/mifare.c
    ${PDA_FIRMWARE_DIR}/os/nfcbeam.c
    ${PDA_FIRMWARE_DIR}/os/recid.c
    ${PDA_FIRMWARE_DIR}/os/exp.c
    ${PDA_FIRMWARE_DIR}/os/part.c
    ${PDA_FIRMWARE_DIR}/os/portcheck.c
    ${PDA_FIRMWARE_DIR}/os/mesh_proto.c
    ${PDA_FIRMWARE_DIR}/os/mesh.c
    ${PDA_FIRMWARE_DIR}/os/cam_proto.c
    ${PDA_FIRMWARE_DIR}/os/camera.c
    ${PDA_FIRMWARE_DIR}/os/scan_dlg.c
    ${PDA_FIRMWARE_DIR}/os/ssh_util.c
    ${PDA_FIRMWARE_DIR}/os/therm_proto.c
    ${PDA_FIRMWARE_DIR}/os/thermal.c
    ${PDA_FIRMWARE_DIR}/os/png_write.c
    ${PDA_FIRMWARE_DIR}/os/fp_proto.c
    ${PDA_FIRMWARE_DIR}/os/sms_pdu.c
    ${PDA_FIRMWARE_DIR}/os/http.c
    ${PDA_FIRMWARE_DIR}/os/cookie.c
    ${PDA_FIRMWARE_DIR}/os/gzip.c
    ${PDA_FIRMWARE_DIR}/os/appnet.c
    ${PDA_FIRMWARE_DIR}/os/wx.c
    ${PDA_FIRMWARE_DIR}/os/wx_city.c
    ${PDA_FIRMWARE_DIR}/os/weather.c
    ${PDA_FIRMWARE_DIR}/os/call.c
    ${PDA_FIRMWARE_DIR}/os/cell.c
    ${PDA_FIRMWARE_DIR}/os/fprint.c
    ${PDA_FIRMWARE_DIR}/os/lock.c
    ${PDA_FIRMWARE_DIR}/os/jpeg.c
    ${PDA_ROOT_DIR}/third_party/tjpgd/tjpgd.c
    ${PDA_FIRMWARE_DIR}/os/find.c
    ${PDA_FIRMWARE_DIR}/os/find_apps.c
    ${PDA_FIRMWARE_DIR}/os/statusbar.c
    ${PDA_FIRMWARE_DIR}/os/priv.c
    ${PDA_FIRMWARE_DIR}/os/sha256.c
    ${PDA_FIRMWARE_DIR}/os/net.c
    ${PDA_FIRMWARE_DIR}/os/air.c
    ${PDA_FIRMWARE_DIR}/os/notify.c
    ${PDA_FIRMWARE_DIR}/os/powerlog.c
    ${PDA_FIRMWARE_DIR}/os/battuse.c
    ${PDA_FIRMWARE_DIR}/os/recent.c
    ${PDA_FIRMWARE_DIR}/os/crypto.c
    ${PDA_FIRMWARE_DIR}/os/sha512.c
    ${PDA_FIRMWARE_DIR}/os/ed25519.c
    ${PDA_FIRMWARE_DIR}/os/x25519.c
    ${PDA_FIRMWARE_DIR}/os/linksec.c
    ${PDA_FIRMWARE_DIR}/os/linknet.c
    ${PDA_FIRMWARE_DIR}/os/devinfo.c
    ${PDA_FIRMWARE_DIR}/os/bench.c
    ${PDA_FIRMWARE_DIR}/os/pda_crypto.c
    ${PDA_FIRMWARE_DIR}/os/wxwatch.c
    ${PDA_FIRMWARE_DIR}/os/macro_fmt.c
    ${PDA_FIRMWARE_DIR}/os/macro.c
    ${PDA_FIRMWARE_DIR}/os/beam_app.c
    ${PDA_FIRMWARE_DIR}/os/bgwake.c
    ${PDA_FIRMWARE_DIR}/os/appset.c
    ${PDA_FIRMWARE_DIR}/os/nmea.c
    ${PDA_FIRMWARE_DIR}/os/gpx.c
    ${PDA_FIRMWARE_DIR}/os/gps.c
    ${PDA_FIRMWARE_DIR}/os/kbd_proto.c
    ${PDA_FIRMWARE_DIR}/os/kbd.c
    ${PDA_FIRMWARE_DIR}/os/adpcm.c
    ${PDA_FIRMWARE_DIR}/os/wav.c
    ${PDA_FIRMWARE_DIR}/os/aud_proto.c
    ${PDA_FIRMWARE_DIR}/os/audio.c
    ${PDA_FIRMWARE_DIR}/os/aout.c
    ${PDA_FIRMWARE_DIR}/os/mime.c
    ${PDA_FIRMWARE_DIR}/os/mail_store.c
    ${PDA_FIRMWARE_DIR}/os/mail_acct.c
    ${PDA_FIRMWARE_DIR}/os/mail.c
    ${PDA_FIRMWARE_DIR}/os/os.c
    ${PDA_FIRMWARE_DIR}/os/fs.c
    ${PDA_FIRMWARE_DIR}/os/late.c
    ${PDA_FIRMWARE_DIR}/os/json.c
    ${PDA_FIRMWARE_DIR}/os/cfg.c
    ${PDA_FIRMWARE_DIR}/os/lang.c
    ${PDA_FIRMWARE_DIR}/os/tr.c
    ${PDA_FIRMWARE_DIR}/os/tr_keys.c
    ${PDA_ROOT_DIR}/assets/gen/tr_table.c
    ${PDA_FIRMWARE_DIR}/os/words.c
    ${PDA_FIRMWARE_DIR}/os/kanji.c
    ${PDA_FIRMWARE_DIR}/os/shortcuts.c
    ${PDA_FIRMWARE_DIR}/os/templates.c
    ${PDA_FIRMWARE_DIR}/os/sounds.c
    ${PDA_FIRMWARE_DIR}/os/volume.c
    ${PDA_FIRMWARE_DIR}/os/dt.c
    ${PDA_FIRMWARE_DIR}/os/alarm.c
    ${PDA_FIRMWARE_DIR}/os/tz.c
    ${PDA_FIRMWARE_DIR}/os/touchcal.c
    ${PDA_FIRMWARE_DIR}/os/battery.c
    ${PDA_FIRMWARE_DIR}/os/lowbatt.c
    ${PDA_FIRMWARE_DIR}/os/safe.c
    ${PDA_FIRMWARE_DIR}/os/light.c
    ${PDA_FIRMWARE_DIR}/os/irlink.c
    ${PDA_FIRMWARE_DIR}/os/irbeam.c
    ${PDA_FIRMWARE_DIR}/os/vtext.c
    ${PDA_FIRMWARE_DIR}/os/seal.c
    ${PDA_FIRMWARE_DIR}/os/media_dec.c
    ${PDA_FIRMWARE_DIR}/os/media.c
    ${PDA_FIRMWARE_DIR}/os/pda_media.c
    ${PDA_FIRMWARE_DIR}/os/radio.c
    ${PDA_FIRMWARE_DIR}/os/pda_radio.c
    ${PDA_FIRMWARE_DIR}/os/strpool.c
    ${PDA_FIRMWARE_DIR}/os/amalloc.c
    ${PDA_FIRMWARE_DIR}/os/pda_api.c
    ${PDA_FIRMWARE_DIR}/os/pda_summary.c
    ${PDA_FIRMWARE_DIR}/os/pda_records.c
    ${PDA_FIRMWARE_DIR}/os/pda_docread.c
    ${PDA_FIRMWARE_DIR}/os/pda_mic.c
    ${PDA_FIRMWARE_DIR}/os/pda_play.c
    ${PDA_FIRMWARE_DIR}/os/pda_ble.c
    ${PDA_FIRMWARE_DIR}/os/game.c
    ${PDA_FIRMWARE_DIR}/os/game_img.c
    ${PDA_FIRMWARE_DIR}/os/game_map.c
    ${PDA_FIRMWARE_DIR}/os/game_tune.c
    ${PDA_FIRMWARE_DIR}/os/keyborrow.c
    ${PDA_FIRMWARE_DIR}/os/stretch.c
    ${PDA_FIRMWARE_DIR}/os/tune.c
    ${PDA_FIRMWARE_DIR}/os/alertwav.c
    ${PDA_FIRMWARE_DIR}/os/alertsnd.c
    ${PDA_FIRMWARE_DIR}/os/alertsnd_pick.c
    ${PDA_FIRMWARE_DIR}/os/glance.c
    ${PDA_FIRMWARE_DIR}/os/remind.c
    ${PDA_FIRMWARE_DIR}/os/open.c
    ${PDA_FIRMWARE_DIR}/os/applog.c
    ${PDA_FIRMWARE_DIR}/os/app_perm.c
    ${PDA_FIRMWARE_DIR}/os/pda_table.c
    ${PDA_FIRMWARE_DIR}/os/native_bin.c
    ${PDA_FIRMWARE_DIR}/os/native_rt.c
    ${PDA_FIRMWARE_DIR}/os/pda_abi.c
    ${PDA_FIRMWARE_DIR}/os/pkg.c
    ${PDA_FIRMWARE_DIR}/os/pkgzip.c
    ${PDA_FIRMWARE_DIR}/os/store_idx.c
    ${PDA_FIRMWARE_DIR}/os/fwimg.c
    ${PDA_FIRMWARE_DIR}/os/fwupd.c
    ${PDA_FIRMWARE_DIR}/os/store.c
    ${PDA_FIRMWARE_DIR}/lua/lua_heap.c
    ${PDA_FIRMWARE_DIR}/lua/lua_rt.c
    ${PDA_FIRMWARE_DIR}/lua/lua_pda.c
    ${PDA_FIRMWARE_DIR}/lua/lua_game.c
    ${PDA_FIRMWARE_DIR}/drivers/sd_spi.c
    ${PDA_FIRMWARE_DIR}/drivers/fat_vol.c
    ${PDA_ROOT_DIR}/third_party/fatfs/ff.c
    ${PDA_ROOT_DIR}/third_party/fatfs/ffunicode.c
    ${PDA_FIRMWARE_DIR}/ui/fb.c
    ${PDA_FIRMWARE_DIR}/ui/font.c
    ${PDA_FIRMWARE_DIR}/ui/font_ja.c
    ${PDA_FIRMWARE_DIR}/ui/kana.c
    ${PDA_FIRMWARE_DIR}/ui/utf8.c
    ${PDA_FIRMWARE_DIR}/ui/accent.c
    ${PDA_FIRMWARE_DIR}/ui/textcmp.c
    ${PDA_FIRMWARE_DIR}/ui/draw.c
    ${PDA_FIRMWARE_DIR}/ui/theme.c
    ${PDA_FIRMWARE_DIR}/ui/form.c
    ${PDA_FIRMWARE_DIR}/ui/wordkeys.c
    ${PDA_FIRMWARE_DIR}/ui/form_more.c
    ${PDA_FIRMWARE_DIR}/ui/rich.c
    ${PDA_FIRMWARE_DIR}/ui/fieldmarks.c
    ${PDA_FIRMWARE_DIR}/ui/toast.c
    ${PDA_FIRMWARE_DIR}/ui/volbar.c
    ${PDA_FIRMWARE_DIR}/ui/say.c
    ${PDA_FIRMWARE_DIR}/ui/grid.c
    ${PDA_FIRMWARE_DIR}/ui/keyspots.c
    ${PDA_FIRMWARE_DIR}/ui/timeline.c
    ${PDA_FIRMWARE_DIR}/ui/tiles.c
    ${PDA_FIRMWARE_DIR}/ui/tokens.c
    ${PDA_FIRMWARE_DIR}/ui/steps.c
    ${PDA_FIRMWARE_DIR}/ui/section.c
    ${PDA_FIRMWARE_DIR}/ui/fieldcheck.c
    ${PDA_FIRMWARE_DIR}/ui/fieldrich.c
    ${PDA_FIRMWARE_DIR}/ui/edit.c
    ${PDA_FIRMWARE_DIR}/ui/modal.c
    ${PDA_FIRMWARE_DIR}/ui/silk.c
    ${PDA_FIRMWARE_DIR}/ui/phonebar.c
    ${PDA_FIRMWARE_DIR}/ui/kbd.c
    ${PDA_FIRMWARE_DIR}/ui/pick.c
    ${PDA_FIRMWARE_DIR}/ui/stroke.c
    ${PDA_FIRMWARE_DIR}/ui/stroke_help.c
    ${PDA_FIRMWARE_DIR}/apps/apps.c
    ${PDA_FIRMWARE_DIR}/apps/icons.c
    ${PDA_FIRMWARE_DIR}/apps/calc/calc.c
    ${PDA_FIRMWARE_DIR}/apps/calc/calc_engine.c
    ${PDA_FIRMWARE_DIR}/apps/calc/calc_modes.c
    ${PDA_FIRMWARE_DIR}/apps/clock/clock.c
    ${PDA_FIRMWARE_DIR}/apps/clock/clock_timer.c
    ${PDA_FIRMWARE_DIR}/apps/clock/clock_alarm.c
    ${PDA_FIRMWARE_DIR}/apps/clock/clock_views.c
    ${PDA_FIRMWARE_DIR}/apps/gallery/gallery.c
    ${PDA_FIRMWARE_DIR}/apps/launcher/launcher.c
    ${PDA_FIRMWARE_DIR}/apps/launcher/launcher_pkg.c
    ${PDA_FIRMWARE_DIR}/apps/launcher/launcher_db.c
    ${PDA_FIRMWARE_DIR}/apps/launcher/launcher_cat.c
    ${PDA_FIRMWARE_DIR}/apps/launcher/launcher_panel.c
    ${PDA_FIRMWARE_DIR}/apps/launcher/launcher_sysicons.c
    ${PDA_FIRMWARE_DIR}/apps/memo/memo.c
    ${PDA_FIRMWARE_DIR}/apps/memo/memo_db.c
    ${PDA_FIRMWARE_DIR}/apps/memo/memo_quick.c
    ${PDA_FIRMWARE_DIR}/apps/todo/todo.c
    ${PDA_FIRMWARE_DIR}/apps/todo/todo_db.c
    ${PDA_FIRMWARE_DIR}/apps/datebook/datebook.c
    ${PDA_FIRMWARE_DIR}/apps/datebook/dbk_db.c
    ${PDA_FIRMWARE_DIR}/apps/datebook/dbk_rule.c
    ${PDA_FIRMWARE_DIR}/apps/datebook/dbk_sub.c
    ${PDA_FIRMWARE_DIR}/apps/datebook/dbk_subs.c
    ${PDA_FIRMWARE_DIR}/apps/address/address.c
    ${PDA_FIRMWARE_DIR}/apps/address/addr_db.c
    ${PDA_FIRMWARE_DIR}/apps/address/bday.c
    ${PDA_FIRMWARE_DIR}/apps/address/addr_pick.c
    ${PDA_FIRMWARE_DIR}/apps/address/addr_who.c
    ${PDA_FIRMWARE_DIR}/apps/address/people.c
    ${PDA_FIRMWARE_DIR}/apps/address/people_ui.c
    ${PDA_FIRMWARE_DIR}/apps/settings/settings.c
    ${PDA_FIRMWARE_DIR}/apps/settings/set_pages.c
    ${PDA_FIRMWARE_DIR}/apps/settings/set_power.c
    ${PDA_FIRMWARE_DIR}/apps/settings/set_voices.c
    ${PDA_FIRMWARE_DIR}/apps/settings/set_battuse.c
    ${PDA_FIRMWARE_DIR}/apps/ir/ir.c
    ${PDA_FIRMWARE_DIR}/apps/ir/ir_code.c
    ${PDA_FIRMWARE_DIR}/apps/ir/ir_db.c
    ${PDA_FIRMWARE_DIR}/apps/nfc/nfc.c
    ${PDA_FIRMWARE_DIR}/apps/sync/sync.c
    ${PDA_FIRMWARE_DIR}/apps/testpattern/testpattern.c
    ${PDA_FIRMWARE_DIR}/apps/welcome/welcome.c
    ${PDA_FIRMWARE_DIR}/apps/help/help.c
    ${PDA_ROOT_DIR}/assets/gen/help.c
    ${PDA_FIRMWARE_DIR}/apps/wifi/wifi.c
    ${PDA_FIRMWARE_DIR}/apps/digitizer/digitizer.c
    ${PDA_FIRMWARE_DIR}/apps/language/language.c
    ${PDA_FIRMWARE_DIR}/apps/words/words.c
    ${PDA_FIRMWARE_DIR}/apps/words/shortcuts_page.c
    ${PDA_FIRMWARE_DIR}/apps/sounds/sounds_app.c
    ${PDA_FIRMWARE_DIR}/apps/parts/parts.c
    ${PDA_FIRMWARE_DIR}/apps/hwtest/hwtest.c
    ${PDA_FIRMWARE_DIR}/apps/bluetooth/bluetooth.c
    ${PDA_FIRMWARE_DIR}/apps/desksync/desksync.c
    ${PDA_FIRMWARE_DIR}/apps/phonesync/phonesync.c
    ${PDA_FIRMWARE_DIR}/apps/phone/phone.c
    ${PDA_FIRMWARE_DIR}/apps/mesh/mesh.c
    ${PDA_FIRMWARE_DIR}/apps/calls/calls.c
    ${PDA_FIRMWARE_DIR}/apps/calls/call_screen.c
    ${PDA_FIRMWARE_DIR}/apps/messages/messages.c
    ${PDA_FIRMWARE_DIR}/apps/messages/msg_log.c
    ${PDA_FIRMWARE_DIR}/apps/weather/weather_app.c
    ${PDA_FIRMWARE_DIR}/apps/weather/wx_icons.c
    ${PDA_FIRMWARE_DIR}/apps/mail/mailapp.c
    ${PDA_FIRMWARE_DIR}/apps/mail/mail_forms.c
    ${PDA_FIRMWARE_DIR}/apps/terminal/term.c
    ${PDA_FIRMWARE_DIR}/apps/terminal/term_shell.c
    ${PDA_FIRMWARE_DIR}/apps/terminal/term_lang.c
    ${PDA_FIRMWARE_DIR}/apps/terminal/term_hosts.c
    ${PDA_FIRMWARE_DIR}/apps/terminal/term_net.c
    ${PDA_FIRMWARE_DIR}/apps/terminal/term_ssh.c
    ${PDA_FIRMWARE_DIR}/apps/terminal/term_keys.c
    ${PDA_FIRMWARE_DIR}/apps/find/find.c
    ${PDA_FIRMWARE_DIR}/apps/notify/notify_app.c
    ${PDA_FIRMWARE_DIR}/apps/nowplaying/nowplaying.c
    ${PDA_FIRMWARE_DIR}/apps/radio/radio_app.c
    ${PDA_FIRMWARE_DIR}/apps/flashlight/flashlight.c
    ${PDA_FIRMWARE_DIR}/apps/macros/macros.c
    ${PDA_FIRMWARE_DIR}/apps/trash/trash.c
    ${PDA_FIRMWARE_DIR}/apps/backup/backup_app.c
    ${PDA_FIRMWARE_DIR}/apps/update/update.c
    ${PDA_FIRMWARE_DIR}/os/backup.c
    ${PDA_FIRMWARE_DIR}/os/screenpic.c
    ${PDA_FIRMWARE_DIR}/apps/trash/trash_app.c
    ${PDA_FIRMWARE_DIR}/apps/security/security.c
    ${PDA_FIRMWARE_DIR}/apps/sketch/sketch.c
    ${PDA_FIRMWARE_DIR}/apps/sketch/sketch_db.c
    ${PDA_FIRMWARE_DIR}/apps/worldclock/worldclock.c
    ${PDA_FIRMWARE_DIR}/apps/expense/expense.c
    ${PDA_FIRMWARE_DIR}/apps/expense/expense_db.c
    ${PDA_FIRMWARE_DIR}/apps/air/air.c
    ${PDA_FIRMWARE_DIR}/apps/camera/cam_app.c
    ${PDA_FIRMWARE_DIR}/apps/thermal/thermal_app.c
    ${PDA_FIRMWARE_DIR}/apps/gps/gps_app.c
    ${PDA_FIRMWARE_DIR}/apps/voice/voice_app.c
    ${PDA_FIRMWARE_DIR}/apps/voice/voice_link.c
    ${PDA_FIRMWARE_DIR}/apps/photos/photos.c
    ${PDA_FIRMWARE_DIR}/apps/files/files.c
    ${PDA_FIRMWARE_DIR}/apps/transfer/transfer.c
    ${PDA_FIRMWARE_DIR}/apps/transfer/xfer_sftp.c
    ${PDA_FIRMWARE_DIR}/apps/transfer/xfer_sites.c
    ${PDA_FIRMWARE_DIR}/apps/store/store_app.c
    ${PDA_FIRMWARE_DIR}/apps/air/air_log.c
    ${PDA_FIRMWARE_DIR}/os/envsense.c
    ${PDA_ROOT_DIR}/third_party/sht4x-driver/src/sht4x.c
    ${PDA_ROOT_DIR}/third_party/bme280-driver/src/bme280.c
    ${PDA_ROOT_DIR}/third_party/scd4x-driver/src/scd4x.c
    ${PDA_ROOT_DIR}/third_party/si4735-driver/src/si4735.c
    ${PDA_ROOT_DIR}/third_party/si4735-driver/src/rds.c
    ${PDA_FIRMWARE_DIR}/apps/reader/reader.c
    ${PDA_FIRMWARE_DIR}/apps/reader/reader_text.c
    ${PDA_FIRMWARE_DIR}/apps/reader/reader_book.c
    ${PDA_ROOT_DIR}/assets/gen/fonts.c
    ${PDA_ROOT_DIR}/assets/gen/sysicons.c
)

# Lua 5.4.7, unmodified. No io/os/package/debug libraries and no linit.c: the app sandbox
# (lua/lua_rt.c) opens the libraries it allows itself.
set(PDA_LUA_CORE lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes
    lparser lstate lstring ltable ltm lundump lvm lzio
    lauxlib lbaselib lcorolib lmathlib lstrlib ltablib lutf8lib)
set(PDA_LUA_SOURCES "")
foreach(f ${PDA_LUA_CORE})
    list(APPEND PDA_LUA_SOURCES ${PDA_ROOT_DIR}/third_party/lua/${f}.c)
endforeach()
list(APPEND PDA_SHARED_SOURCES ${PDA_LUA_SOURCES})
# Built as shipped, without our warning flags.
set_source_files_properties(${PDA_LUA_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")

# Definitions for every target that builds or links the shared code. LUA_USER_H: lua.h
# includes our Lua settings (lua/lua_user.h) everywhere it is used.
set(PDA_SHARED_DEFINITIONS LUA_USER_H="lua/lua_user.h")
# The contact sent in web requests' User-Agent (os/http.h): the maker's site or a support
# address; empty sends the product name only. A release build must set it (MET Norway).
set(PDA_HTTP_CONTACT "" CACHE STRING "Contact in HTTP User-Agent (site or email)")
if(PDA_HTTP_CONTACT)
    list(APPEND PDA_SHARED_DEFINITIONS PDA_HTTP_CONTACT="${PDA_HTTP_CONTACT}")
endif()
# Updates over Wi-Fi (os/fwupd.c, docs/firmware-update.md): the key whose signatures the
# firmware trusts (64 hex digits, from `tools/mkfwu.py keygen`) and where it looks for new
# versions. Without a key nothing is installed over Wi-Fi or from the card. The simulator uses
# the test key in tests/data/update/ (sim/CMakeLists.txt); a release build sets its own.
set(PDA_UPDATE_KEY "" CACHE STRING "Public key for firmware updates (64 hex digits)")
set(PDA_UPDATE_URL "" CACHE STRING "Where firmware updates are looked for (https://.../)")
if(PDA_UPDATE_KEY)
    list(APPEND PDA_SHARED_DEFINITIONS PDA_UPDATE_KEY="${PDA_UPDATE_KEY}")
endif()
if(PDA_UPDATE_URL)
    list(APPEND PDA_SHARED_DEFINITIONS PDA_UPDATE_URL="${PDA_UPDATE_URL}")
endif()

set(PDA_SHARED_INCLUDE_DIRS
    ${PDA_FIRMWARE_DIR}
    ${PDA_FIRMWARE_DIR}/hal
    ${PDA_FIRMWARE_DIR}/drivers        # ffconf.h
    ${PDA_ROOT_DIR}/third_party/fatfs
    ${PDA_ROOT_DIR}/third_party/tjpgd  # tjpgdcnf.h is ours, in drivers/
    ${PDA_ROOT_DIR}/third_party/lua
    ${PDA_ROOT_DIR}/sdk/include        # pda.h
    ${PDA_ROOT_DIR}/third_party/sht4x-driver/include   # the Environment Sensor module
    ${PDA_ROOT_DIR}/third_party/si4735-driver/include  # the radio (built in, or the Radio module)
    ${PDA_ROOT_DIR}/third_party/bme280-driver/include
    ${PDA_ROOT_DIR}/third_party/scd4x-driver/include
)

include(${CMAKE_CURRENT_LIST_DIR}/media.cmake) # MP3 and Opus decoders
include(${CMAKE_CURRENT_LIST_DIR}/speech.cmake) # text read aloud (SVOX Pico)

# Third-party FatFs and TJpgDec: built as shipped, without our warning flags.
set_source_files_properties(
    ${PDA_ROOT_DIR}/third_party/fatfs/ff.c ${PDA_ROOT_DIR}/third_party/fatfs/ffunicode.c
    PROPERTIES COMPILE_OPTIONS "-w")
# TJpgDec's IDCT can overflow int on a damaged file (seen with UBSan; wrong pixels, no
# memory errors under ASan): -fwrapv makes that defined behaviour.
set_source_files_properties(${PDA_ROOT_DIR}/third_party/tjpgd/tjpgd.c
    PROPERTIES COMPILE_OPTIONS "-w;-fwrapv")
