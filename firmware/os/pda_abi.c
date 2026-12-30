/*
 * pda_abi.c — compile-time guard for the frozen pda.h v1 ABI. Compiled into the
 * simulator and the firmware; it contains no code. If one of these checks fails, the
 * change breaks apps built against v1: undo it, or bump PDA_API_VERSION (with approval,
 * CLAUDE.md §6) and update the checks. Additions bump PDA_API_REVISION and get new
 * checks here.
 */
#include "ui/grid.h"
#include "ui/keyspots.h"
#include "ui/timeline.h"
#include "ui/tokens.h"
#include "ui/steps.h"
#include "ui/section.h"
#include "ui/fieldcheck.h"
#include "ui/fieldrich.h"
#include "os/scan_dlg.h"
#include "os/radio.h"
#include "os/speech.h"
#include <stddef.h>

#include "os/dt.h"
#include "os/exp.h"
#include "os/powerlog.h"
#include "os/wx.h"
#include "hal.h"
#include "pda.h"

#define ABI(cond) _Static_assert(cond, "pda.h v1 ABI changed: " #cond)

ABI(PDA_API_VERSION == 1);
ABI(PDA_API_REVISION >= 18);
ABI(PDA_EVT_ROW_MOVED == 13);
ABI(PDA_EVT_ROW_MENU == 12);

/* Revision 2: launcher categories (the names are compared as text by the launcher) */
ABI(sizeof(PDA_CAT_ORGANIZER) == 10 && sizeof(PDA_CAT_UTILITIES) == 10);
ABI(sizeof(PDA_CAT_COMMUNICATION) == 14 && sizeof(PDA_CAT_READING) == 8);
ABI(sizeof(PDA_CAT_CREATIVE) == 9 && sizeof(PDA_CAT_GAMES) == 6 && sizeof(PDA_CAT_SYSTEM) == 7);
ABI(PDA_CATS_MAX == 4 && PDA_CAT_NAME_MAX == 20);

/* Errors */
ABI(PDA_OK == 0 && PDA_E_IO == -1 && PDA_E_NOENT == -2 && PDA_E_EXIST == -3);
ABI(PDA_E_NOSPC == -4 && PDA_E_INVAL == -5 && PDA_E_LIMIT == -6 && PDA_E_NOMEM == -7);

/* Screen and colors */
ABI(PDA_SCREEN_W == 240 && PDA_SCREEN_H == 240);
ABI(sizeof(pda_color_t) == 1);
/* Revision 1 */
ABI(sizeof(pda_screen_t) == 8 && offsetof(pda_screen_t, width) == 0);
ABI(offsetof(pda_screen_t, height) == 2 && offsetof(pda_screen_t, pitch_um) == 4);
ABI(offsetof(pda_screen_t, flags) == 6 && PDA_SCREEN_COLOR == 0x01);
ABI(PDA_BLACK == 0 && PDA_BLUE == 1 && PDA_GREEN == 2 && PDA_CYAN == 3);
ABI(PDA_RED == 4 && PDA_MAGENTA == 5 && PDA_YELLOW == 6 && PDA_WHITE == 7);
ABI(PDA_ROLE_BG == 0x80 && PDA_ROLE_TEXT == 0x81 && PDA_ROLE_FRAME == 0x82);
ABI(PDA_ROLE_ACCENT == 0x83 && PDA_ROLE_SELECT_BG == 0x84 && PDA_ROLE_SELECT_TEXT == 0x85);
ABI(PDA_ROLE_FIELD_LINE == 0x86 && PDA_ROLE_INK == 0x87 && PDA_ROLE_TITLE_BG == 0x88);
ABI(PDA_ROLE_TITLE_TEXT == 0x89);
ABI(PDA_FONT_STD == 0 && PDA_FONT_BOLD == 1 && PDA_FONT_LARGE == 2 && PDA_FONT_SMALL == 3);

/* Events */
ABI(PDA_EVT_NONE == 0 && PDA_EVT_PEN_DOWN == 1 && PDA_EVT_PEN_MOVE == 2);
ABI(PDA_EVT_PEN_UP == 3 && PDA_EVT_KEY_DOWN == 4 && PDA_EVT_KEY_UP == 5);
ABI(PDA_EVT_CHAR == 6 && PDA_EVT_CONTROL == 7 && PDA_EVT_MENU == 8);
ABI(PDA_EVT_TIMER == 9 && PDA_EVT_REDRAW == 10);
ABI(PDA_KEY_UP == 1 && PDA_KEY_DOWN == 2 && PDA_KEY_LEFT == 3 && PDA_KEY_RIGHT == 4);
ABI(PDA_KEY_MENU == 5 && PDA_KEY_FIND == 6);
ABI(sizeof(pda_event_t) == 16);
ABI(offsetof(pda_event_t, type) == 0 && offsetof(pda_event_t, key) == 2);
ABI(offsetof(pda_event_t, x) == 4 && offsetof(pda_event_t, y) == 6);
ABI(offsetof(pda_event_t, id) == 8 && offsetof(pda_event_t, value) == 10);
ABI(offsetof(pda_event_t, time_ms) == 12);
ABI(offsetof(pda_app_t, api_version) == 0);
ABI(offsetof(pda_app_t, start) == sizeof(void *) &&
    offsetof(pda_app_t, event) == 2 * sizeof(void *));
ABI(offsetof(pda_app_t, stop) == 3 * sizeof(void *) && sizeof(pda_app_t) == 4 * sizeof(void *));

/* Controls */
ABI(PDA_CTL_LABEL == 0 && PDA_CTL_BUTTON == 1 && PDA_CTL_PUSH == 2 && PDA_CTL_CHECK == 3);
ABI(PDA_CTL_FIELD == 4 && PDA_CTL_LIST == 5 && PDA_CTL_POPUP == 6);
ABI(PDA_CTL_REPEAT == 7 && PDA_CTL_SCROLL == 8 && PDA_CTL_TABLE == 9 && PDA_CTL_GADGET == 10);
ABI(PDA_CTL_DATE == 11 && PDA_CTL_TIME == 12 && PDA_CTL_SLIDER == 13 && PDA_CTL_PROGRESS == 14);
ABI(PDA_CTL_STEPPER == 15 && PDA_CTL_TABS == 16 && PDA_CTL_BITMAP == 17);
ABI(PDA_CTL_F_NO_TIME == 0x20u);
ABI(PDA_MAX_CONTROLS == 256 && PDA_TEXT_MAX == 63); /* 32 before revision 12 */
ABI(PDA_CTL_F_CENTER == 0x01u && PDA_CTL_F_RIGHT == 0x02u && PDA_CTL_F_NOFRAME == 0x04u);
ABI(PDA_CTL_F_MULTILINE == 0x08u && PDA_CTL_F_READONLY == 0x10u);

/* Menus, dialogs */
ABI(PDA_MAX_MENUS == 4 && PDA_MAX_MENU_ITEMS == 10);
ABI(PDA_ALERT_INFO == 0 && PDA_ALERT_CONFIRM == 1 && PDA_ALERT_WARNING == 2);
ABI(PDA_ALERT_ERROR == 3);

/* Time */
ABI(sizeof(pda_datetime_t) == 8);
ABI(offsetof(pda_datetime_t, year) == 0 && offsetof(pda_datetime_t, month) == 2);
ABI(offsetof(pda_datetime_t, day) == 3 && offsetof(pda_datetime_t, hour) == 4);
ABI(offsetof(pda_datetime_t, min) == 5 && offsetof(pda_datetime_t, sec) == 6);
ABI(offsetof(pda_datetime_t, wday) == 7);

/* Files */
ABI(PDA_FILE_NAME_MAX == 31);

/* Function signatures: a changed parameter or return type makes these initializers
 * incompatible, which is an error. */
#define SIG(fn, type)                                                                              \
    extern __typeof__(type) const pda_abi_sig_##fn;                                                \
    __typeof__(type) const pda_abi_sig_##fn = fn

SIG(pda_api_version, uint32_t (*)(void));
SIG(pda_api_revision, uint32_t (*)(void));
SIG(pda_color_mode, bool (*)(void));
SIG(pda_clear, void (*)(pda_color_t));
SIG(pda_pixel, void (*)(int, int, pda_color_t));
SIG(pda_line, void (*)(int, int, int, int, pda_color_t));
SIG(pda_rect, void (*)(int, int, int, int, pda_color_t));
SIG(pda_fill_rect, void (*)(int, int, int, int, pda_color_t));
SIG(pda_round_rect, void (*)(int, int, int, int, int, pda_color_t));
SIG(pda_fill_round_rect, void (*)(int, int, int, int, int, pda_color_t));
SIG(pda_fill_circle, void (*)(int, int, int, pda_color_t));
SIG(pda_bitmap, void (*)(int, int, int, int, const uint8_t *, pda_color_t));
SIG(pda_text, int (*)(pda_font_t, int, int, const char *, pda_color_t));
SIG(pda_text_width, int (*)(pda_font_t, const char *));
SIG(pda_font_height, int (*)(pda_font_t));
SIG(pda_title, void (*)(const char *));
SIG(pda_set_timer, void (*)(int32_t));
SIG(pda_exit, void (*)(void));
SIG(pda_ctl_add, int (*)(uint16_t, pda_ctl_kind_t, int, int, int, int, const char *, unsigned));
SIG(pda_ctl_field, int (*)(uint16_t, int, int, int, int, char *, int, unsigned));
SIG(pda_ctl_clear, void (*)(void));
SIG(pda_ctl_remove, int (*)(uint16_t));
SIG(pda_ctl_set_text, int (*)(uint16_t, const char *));
SIG(pda_ctl_set_value, int (*)(uint16_t, int));
SIG(pda_ctl_get_value, int (*)(uint16_t));
SIG(pda_ctl_set_items, int (*)(uint16_t, const char *const *, int));
SIG(pda_ctl_set_group, int (*)(uint16_t, int));
SIG(pda_ctl_set_font, int (*)(uint16_t, pda_font_t));
SIG(pda_ctl_show, int (*)(uint16_t, bool));
SIG(pda_ctl_focus, int (*)(uint16_t));
SIG(pda_form_draw, void (*)(void));
SIG(pda_ctl_draw, void (*)(uint16_t));
SIG(pda_menu_add, int (*)(const char *, uint16_t, const char *, char));
SIG(pda_menu_clear, void (*)(void));
SIG(pda_alert, int (*)(pda_alert_kind_t, const char *, const char *, const char *));
SIG(pda_time, int64_t (*)(void));
SIG(pda_millis, uint32_t (*)(void));
SIG(pda_datetime, void (*)(int64_t, pda_datetime_t *));
SIG(pda_file_read, int (*)(const char *, void *, int));
SIG(pda_file_size, int (*)(const char *));
SIG(pda_file_write, int (*)(const char *, const void *, int));
SIG(pda_file_remove, int (*)(const char *));
SIG(pda_file_list, int (*)(int, char *, int));
SIG(pda_log, void (*)(const char *));
SIG(pda_battery_percent, int (*)(void));
SIG(pda_beep, void (*)(int, int));

/* Revision 4: memory; the native ABI (pda_native.h). The table's order is append-only
 * (sdk/native/pda_api.list, tools/pdaapi.py --check); its header fields are fixed here. */
#include "pda_native.h"
ABI(offsetof(pda_api_table_t, size) == 0 && offsetof(pda_api_table_t, version) == 4);
ABI(offsetof(pda_api_table_t, revision) == 8 && offsetof(pda_api_table_t, count) == 12);
ABI(offsetof(pda_api_table_t, api_version) == 16);
ABI(sizeof(pda_bin_header_t) == 40 && PDA_BIN_MAGIC == 0x4E4D4C41u && PDA_BIN_FORMAT == 1);
ABI(offsetof(pda_bin_header_t, image_size) == 12 && offsetof(pda_bin_header_t, entry) == 20);
ABI(offsetof(pda_bin_header_t, reloc_count) == 24 && offsetof(pda_bin_header_t, crc32) == 28);
ABI(offsetof(pda_bin_header_t, flags) == 32 && PDA_BIN_F_ALIGN_64K == 1);
ABI(PDA_RELOC_MOVT == 0x80000000u && PDA_RELOC_OFFSET == 0x3FFFFFFFu);
ABI(offsetof(pda_app_t, api_version) == 0);

/* Revision 6: the location */
ABI(PDA_LOC_3D == 0x01 && PDA_LOC_ALT == 0x02 && PDA_LOC_COURSE == 0x04);
ABI(sizeof(pda_location_t) == 32 && offsetof(pda_location_t, lat_e7) == 0);
ABI(offsetof(pda_location_t, lon_e7) == 4 && offsetof(pda_location_t, alt_cm) == 8);
ABI(offsetof(pda_location_t, speed_cms) == 12 && offsetof(pda_location_t, course_cdeg) == 14);
ABI(offsetof(pda_location_t, accuracy_dm) == 16 && offsetof(pda_location_t, sats) == 18);
ABI(offsetof(pda_location_t, flags) == 19 && offsetof(pda_location_t, reserved) == 20);
ABI(offsetof(pda_location_t, time) == 24);

/* Revision 7: expansion modules (the flag bits are the ID EEPROM's, os/exp.h) */
ABI(PDA_E_BUSY == -8 && PDA_EVT_MODULE == 11);
ABI(PDA_MODULE_READY == 1 && PDA_MODULE_REMOVED == 2 && PDA_MODULE_INT == 3 &&
    PDA_MODULE_DATA == 4);
ABI(PDA_MODULE_F_UART == EXP_FLAG_UART && PDA_MODULE_F_SPI == EXP_FLAG_SPI &&
    PDA_MODULE_F_INT == EXP_FLAG_INT && PDA_MODULE_F_OPEN == EXP_FLAG_OPEN &&
    PDA_MODULE_F_APP_POWER == EXP_FLAG_APP_POWER);
ABI(PDA_MODULE_DATA_SIZE == EXP_ID_DATA_SIZE && PDA_MODULE_DATA_SIZE == 186);
ABI(sizeof(pda_module_t) == 64 && offsetof(pda_module_t, vendor) == 0);
ABI(offsetof(pda_module_t, product) == 2 && offsetof(pda_module_t, revision) == 4);
ABI(offsetof(pda_module_t, flags) == 5 && offsetof(pda_module_t, max_ma) == 6);
ABI(offsetof(pda_module_t, baud) == 8 && offsetof(pda_module_t, app) == 12);
ABI(offsetof(pda_module_t, name) == 29 && offsetof(pda_module_t, powered) == 62);
ABI(offsetof(pda_module_t, reserved) == 63);

/* Revision 8: control styles (the values are the form's, ui/form.h) and dialogs */
#include "ui/form.h"
#include "ui/tiles.h"
ABI(PDA_CTL_F_PASSWORD == 0x40u && PDA_CTL_F_NUMBER == 0x80u && PDA_STYLE_DEFAULT == 0);
ABI(PDA_STYLE_BUTTON_DEFAULT == UI_S_BUTTON_DEFAULT && PDA_STYLE_BUTTON_DEFAULT == 1);
ABI(PDA_STYLE_BUTTON_SQUARE == UI_S_BUTTON_SQUARE && PDA_STYLE_BUTTON_SQUARE == 2);
ABI(PDA_STYLE_BUTTON_SMALL == UI_S_BUTTON_SMALL && PDA_STYLE_BUTTON_SMALL == 3);
ABI(PDA_STYLE_BUTTON_ICON == UI_S_BUTTON_ICON && PDA_STYLE_BUTTON_ICON == 4);
ABI(PDA_STYLE_PUSH_SEGMENT == UI_S_PUSH_SEGMENT && PDA_STYLE_PUSH_SEGMENT == 1);
ABI(PDA_STYLE_CHECK_RADIO == UI_S_CHECK_RADIO && PDA_STYLE_CHECK_RADIO == 1);
ABI(PDA_STYLE_CHECK_SWITCH == UI_S_CHECK_SWITCH && PDA_STYLE_CHECK_SWITCH == 2);
ABI(PDA_STYLE_REPEAT_UP == UI_S_REPEAT_UP && PDA_STYLE_REPEAT_UP == 1);
ABI(PDA_STYLE_REPEAT_DOWN == UI_S_REPEAT_DOWN && PDA_STYLE_REPEAT_DOWN == 2);
ABI(PDA_STYLE_REPEAT_LEFT == UI_S_REPEAT_LEFT && PDA_STYLE_REPEAT_LEFT == 3);
ABI(PDA_STYLE_REPEAT_RIGHT == UI_S_REPEAT_RIGHT && PDA_STYLE_REPEAT_RIGHT == 4);
ABI(PDA_STYLE_FIELD_BOXED == UI_S_FIELD_BOXED && PDA_STYLE_FIELD_BOXED == 1);
ABI(PDA_STYLE_LIST_COLUMNS == UI_S_LIST_COLUMNS && PDA_STYLE_LIST_COLUMNS == 0x01);
ABI(PDA_STYLE_LIST_CHECKS == UI_S_LIST_CHECKS && PDA_STYLE_LIST_CHECKS == 0x02);
ABI(PDA_STYLE_LABEL_WRAP == UI_S_LABEL_WRAP && PDA_STYLE_LABEL_WRAP == 0x01);
ABI(PDA_STYLE_LABEL_HEADING == UI_S_LABEL_HEADING && PDA_STYLE_LABEL_HEADING == 0x02);
ABI(PDA_STYLE_LABEL_REVERSED == UI_S_LABEL_REVERSED && PDA_STYLE_LABEL_REVERSED == 0x04);
ABI(PDA_STYLE_SLIDER_VERTICAL == UI_S_SLIDER_VERTICAL && PDA_STYLE_SLIDER_VERTICAL == 0x01);
ABI(PDA_STYLE_SLIDER_TICKS == UI_S_SLIDER_TICKS && PDA_STYLE_SLIDER_TICKS == 0x02);
ABI(PDA_STYLE_SLIDER_VALUE == UI_S_SLIDER_VALUE && PDA_STYLE_SLIDER_VALUE == 0x04);
ABI(PDA_STYLE_PROGRESS_SEGMENT == UI_S_PROGRESS_SEGMENT && PDA_STYLE_PROGRESS_SEGMENT == 1);
ABI(PDA_STYLE_PROGRESS_CHOMP == UI_S_PROGRESS_CHOMP && PDA_STYLE_PROGRESS_CHOMP == 2);

/* Revision 9: charts, icons, months, keypads; more styles */
ABI(PDA_CTL_CHART == 18 && PDA_CTL_ICON == 19 && PDA_CTL_MONTH == 20 && PDA_CTL_KEYPAD == 21);
ABI(PDA_STYLE_LABEL_BADGE == UI_S_LABEL_BADGE && PDA_STYLE_LABEL_BADGE == 0x08);
ABI(PDA_STYLE_LABEL_RULE == UI_S_LABEL_RULE && PDA_STYLE_LABEL_RULE == 0x10);
ABI(PDA_STYLE_LABEL_RULE_DOTTED == UI_S_LABEL_RULE_DOTTED && PDA_STYLE_LABEL_RULE_DOTTED == 0x18);
ABI(PDA_STYLE_LABEL_GROUP == UI_S_LABEL_GROUP && PDA_STYLE_LABEL_GROUP == 0x20);
ABI(PDA_STYLE_LABEL_DIGITS == UI_S_LABEL_DIGITS && PDA_STYLE_LABEL_DIGITS == 0x28);
ABI(PDA_STYLE_FIELD_SEARCH == UI_S_FIELD_SEARCH && PDA_STYLE_FIELD_SEARCH == 2);
ABI(PDA_STYLE_LIST_DETAILS == UI_S_LIST_DETAILS && PDA_STYLE_LIST_DETAILS == 0x04);
ABI(PDA_STYLE_CHART_LINE == UI_S_CHART_LINE && PDA_STYLE_CHART_BAR == UI_S_CHART_BAR &&
    PDA_STYLE_CHART_SPARK == UI_S_CHART_SPARK && PDA_STYLE_CHART_DOTS == UI_S_CHART_DOTS);
ABI(PDA_STYLE_CHART_LINE == 0 && PDA_STYLE_CHART_BAR == 1 && PDA_STYLE_CHART_SPARK == 2 &&
    PDA_STYLE_CHART_DOTS == 3);
ABI(PDA_STYLE_KEYPAD_DIGITS == UI_S_KEYPAD_DIGITS && PDA_STYLE_KEYPAD_PHONE == UI_S_KEYPAD_PHONE &&
    PDA_STYLE_KEYPAD_HEX == UI_S_KEYPAD_HEX && PDA_STYLE_KEYPAD_HEX == 2);
ABI(PDA_ICON_ALARM == 0 && PDA_ICON_WIFI == 7 && PDA_ICON_HOME == 12 && PDA_ICON_FLAG == 23);
ABI(PDA_ICON_COUNT == 32 && PDA_ICON_POWER == 31);

/* Revision 10: the ink pad and more styles */
ABI(PDA_CTL_SKETCH == 22);
ABI(PDA_STYLE_BUTTON_HOLD == UI_S_BUTTON_HOLD && PDA_STYLE_BUTTON_HOLD == 5);
ABI(PDA_STYLE_PROGRESS_GAUGE == UI_S_PROGRESS_GAUGE && PDA_STYLE_PROGRESS_GAUGE == 3);
ABI(PDA_STYLE_PROGRESS_DOTS == UI_S_PROGRESS_DOTS && PDA_STYLE_PROGRESS_DOTS == 4);
ABI(PDA_STYLE_SLIDER_STARS == UI_S_SLIDER_STARS && PDA_STYLE_SLIDER_STARS == 0x08);
ABI(PDA_STYLE_LIST_GRID == UI_S_LIST_GRID && PDA_STYLE_LIST_GRID == 0x08);
ABI(PDA_STYLE_LIST_OUTLINE == UI_S_LIST_OUTLINE && PDA_STYLE_LIST_OUTLINE == 0x10);
ABI(PDA_STYLE_FIELD_COMBO == UI_S_FIELD_COMBO && PDA_STYLE_FIELD_COMBO == 3);
ABI(PDA_STYLE_TABS_TOOLBAR == UI_S_TABS_TOOLBAR && PDA_STYLE_TABS_TOOLBAR == 1);
ABI(PDA_STYLE_TABS_SWATCH == UI_S_TABS_SWATCH && PDA_STYLE_TABS_SWATCH == 2);
ABI(PDA_STYLE_SKETCH_SIGN == UI_S_SKETCH_SIGN && PDA_STYLE_SKETCH_SIGN == 1);
/* Revision 11: the scroll pane. */
ABI(PDA_CTL_PANE == 23);
ABI(PDA_STYLE_PANE_FRAME == UI_S_PANE_FRAME && PDA_STYLE_PANE_FRAME == 1);
/* Revision 13: the new styles are the UI's own values. */
ABI(PDA_STYLE_LABEL_MIDDLE == UI_S_LABEL_MIDDLE && PDA_STYLE_LABEL_MIDDLE == 0x40);
ABI(PDA_STYLE_LIST_ICONS == UI_S_LIST_ICONS && PDA_STYLE_LIST_ICONS == 0x20);
ABI(PDA_STYLE_LIST_REORDER == UI_S_LIST_REORDER && PDA_STYLE_LIST_REORDER == 0x40);
ABI(PDA_STYLE_POPUP_BUTTON == UI_S_POPUP_BUTTON && PDA_STYLE_POPUP_BUTTON == 1);
ABI(PDA_STYLE_FIELD_SUGGEST == UI_S_FIELD_SUGGEST && PDA_STYLE_FIELD_SUGGEST == 4);
ABI(PDA_STYLE_FIELD_VIEW == UI_S_FIELD_VIEW && PDA_STYLE_FIELD_VIEW == 5);
ABI(PDA_STYLE_STEPPER_INLINE == UI_S_STEPPER_INLINE && PDA_STYLE_STEPPER_INLINE == 1);
ABI(PDA_STYLE_STEPPER_WHEEL == UI_S_STEPPER_WHEEL && PDA_STYLE_STEPPER_WHEEL == 2);
ABI(PDA_STYLE_STEPPER_PAGES == UI_S_STEPPER_PAGES && PDA_STYLE_STEPPER_PAGES == 3);
ABI(PDA_STYLE_PROGRESS_METER == UI_S_PROGRESS_METER && PDA_STYLE_PROGRESS_METER == 5);
ABI(PDA_STYLE_PROGRESS_BUSY == UI_S_PROGRESS_BUSY && PDA_STYLE_PROGRESS_BUSY == 6);
ABI(PDA_STYLE_SLIDER_HEARTS == (UI_S_SLIDER_STARS | UI_S_SLIDER_HEARTS) &&
    PDA_STYLE_SLIDER_HEARTS == 0x18);
ABI(PDA_STYLE_SLIDER_ROUND == (UI_S_SLIDER_STARS | UI_S_SLIDER_ROUND) &&
    PDA_STYLE_SLIDER_ROUND == 0x28);
ABI(PDA_STYLE_TABS_SEGMENT == UI_S_TABS_SEGMENT && PDA_STYLE_TABS_SEGMENT == 3);
ABI(PDA_STYLE_TABS_BOTTOM == UI_S_TABS_BOTTOM && PDA_STYLE_TABS_BOTTOM == 4);
ABI(PDA_STYLE_SCROLL_ARROWS == UI_S_SCROLL_ARROWS && PDA_STYLE_SCROLL_ARROWS == 1);

/* Revision 20: summaries. Layouts as apps compiled against them see them; the kinds and
 * conditions are the system's own values. */
ABI(PDA_API_REVISION >= 20 && PDA_SUMMARY_TEXT == 64 && PDA_WX_NONE == WX_NONE);
ABI(sizeof(pda_agenda_item_t) == 80 && offsetof(pda_agenda_item_t, title) == 16);
ABI(sizeof(pda_todo_item_t) == 80 && offsetof(pda_todo_item_t, text) == 12);
ABI(sizeof(pda_unread_t) == 8);
ABI(sizeof(pda_wx_day_t) == 16);
ABI(offsetof(pda_forecast_t, days) == 96 && offsetof(pda_forecast_t, alert) == 212 &&
    sizeof(pda_forecast_t) == 264);
ABI(sizeof(pda_power_event_t) == 16 && sizeof(pda_place_t) == 88);
ABI((int)PDA_WX_CLEAR == (int)WX_CLEAR && (int)PDA_WX_SNOW == (int)WX_SNOW &&
    (int)PDA_WX_WIND == (int)WX_WIND && (int)PDA_WX_WIND + 1 == (int)WX_COND_COUNT);
ABI((int)PDA_PWR_START == (int)PWRLOG_START && (int)PDA_PWR_OFF == (int)PWRLOG_OFF &&
    (int)PDA_PWR_BACKGROUND == (int)PWRLOG_BACKGROUND &&
    (int)PDA_PWR_SAMPLE == (int)PWRLOG_SAMPLE);
ABI(PDA_POWER_USB == HAL_PWR_USB && PDA_POWER_PAD == HAL_PWR_WIRELESS &&
    PDA_POWER_CHARGING == HAL_PWR_CHARGING && PDA_POWER_FULL == HAL_PWR_FULL &&
    PDA_POWER_FAULT == HAL_PWR_FAULT);
ABI(PDA_API_REVISION >= 21 && PDA_E_AUTH == -9 && PDA_PBKDF2_MAX_ITERATIONS == 2000000 &&
    PDA_RANDOM_MAX == 4096);
/* Revision 22: styled text views. */
ABI(PDA_API_REVISION >= 22 && PDA_CTL_TEXTVIEW == 24 && PDA_LONG_TEXT_MAX == 32767);
ABI(PDA_STYLE_TEXTVIEW_FRAME == UI_S_RICH_FRAME && PDA_STYLE_TEXTVIEW_FRAME == 1);
/* Revision 23: QR codes, the symbol picker. */
ABI(PDA_API_REVISION >= 23 && PDA_CTL_QR == 25 && PDA_QR_MAX == 2953);
ABI(PDA_STYLE_QR_LOW == 1 && PDA_STYLE_QR_QUARTILE == 2 && PDA_STYLE_QR_HIGH == 3);
/* Revision 24: picture views. */
ABI(PDA_API_REVISION >= 24 && PDA_CTL_PICTURE == 26 && PDA_E_FORMAT == -10);
ABI(PDA_STYLE_PICTURE_PLAIN == 1 && PDA_STYLE_PICTURE_FRAME == 2);
/* Revision 25: sortable tables, several rows chosen, trees, path bars, field hints. */
ABI(PDA_API_REVISION >= 25 && PDA_EVT_SORT == 14);
ABI(PDA_STYLE_LIST_MULTI == UI_S_LIST_MULTI && PDA_STYLE_LIST_MULTI == 0x80);
ABI(PDA_STYLE_TABS_PATH == UI_S_TABS_PATH && PDA_STYLE_TABS_PATH == 5);
/* Revision 26: durations, countdowns, week strips. */
ABI(PDA_API_REVISION >= 26 && PDA_CTL_DURATION == 27 && PDA_CTL_COUNTDOWN == 28 &&
    PDA_DURATION_MAX == 359999);
ABI(PDA_STYLE_DURATION_SECONDS == 1 && PDA_STYLE_COUNTDOWN_UP == 1 &&
    PDA_STYLE_COUNTDOWN_DIGITS == 2);
ABI(PDA_STYLE_MONTH_WEEK == UI_S_MONTH_WEEK && PDA_STYLE_MONTH_WEEK == 1);
/* Revision 27: two sides. */
ABI(PDA_API_REVISION >= 27 && PDA_CTL_SPLIT == 29);
ABI(PDA_STYLE_SPLIT_ONE == UI_S_SPLIT_ONE && PDA_STYLE_SPLIT_BOTH == UI_S_SPLIT_BOTH);
/* Revision 28: keyboard focus. */
ABI(PDA_API_REVISION >= 28);
/* Revision 29: the network. */
ABI(PDA_API_REVISION >= 29 && PDA_EVT_NET == 15 && PDA_E_DENIED == -11 && PDA_NET_MAX == 4);
ABI(PDA_NET_DONE == 1 && PDA_NET_CLOSED == 5 && PDA_NET_E_OFFLINE == -100 &&
    PDA_NET_E_NOMEM == -113);
ABI(PDA_HTTP_F_RAW == 4 && PDA_NET_F_TLS == 1 && PDA_NET_F_TOFU == 2);
ABI(sizeof(pda_http_answer_t) == 72);
/* Revision 30: documents for other apps. */
ABI(PDA_API_REVISION >= 30 && PDA_DOC_BOOK == 1 && PDA_DOC_TITLE_MAX == 63);
/* Revision 31: the apps' records. */
ABI(PDA_API_REVISION >= 31 && PDA_REC_EVENT == 1 && PDA_REC_CONTACT == 2 && PDA_REC_TODO == 3);
ABI(PDA_API_REVISION >= 63 && PDA_REC_EXPENSE == 4);
ABI(PDA_REC_ID_MAX == 64 && PDA_REC_TEXT_MAX == 128 * 1024 && PDA_REC_F_BIG == 4);
ABI(PDA_API_REVISION >= 32 && PDA_DOC_MAP == 2 && PDA_DOC_TRACK == 3);
ABI(sizeof(pda_rec_info_t) == 80 && offsetof(pda_rec_info_t, changed) == 64 &&
    offsetof(pda_rec_info_t, sum) == 72);
ABI(offsetof(pda_http_request_t, body_len) == 4 * sizeof(void *) &&
    sizeof(pda_http_request_t) == 4 * sizeof(void *) + 12 + (sizeof(void *) == 8 ? 4 : 0));
/* Revision 34: word suggestions per field. */
ABI(PDA_API_REVISION >= 34);
/* Revision 35: text-view markup (no new functions); 36: big files in parts. */
ABI(PDA_API_REVISION >= 36);
/* Revision 37: features. Their numbers and names never change. */
ABI(PDA_API_REVISION >= 37 && PDA_EVT_FEATURE == 16 && PDA_FEAT_WIFI == 1 &&
    PDA_FEAT_LOCATION == 6 && PDA_FEAT_SERIAL == 16 && PDA_FEAT_MODULES == 21 &&
    PDA_HERE_BUILTIN == 1 && PDA_HERE_MODULE == 2);
/* Revision 38: sounds. */
ABI(PDA_API_REVISION >= 38 && PDA_FEAT_SOUND == 22 && PDA_FEAT_VIBRATE == 23 &&
    PDA_SOUND_NONE == 0 && PDA_SOUND_KEY == 1 && PDA_SOUND_MESSAGE == 2 && PDA_SOUND_ALARM == 3);
/* Revision 39: choosing by typing, staying awake, the microphone. */
ABI(PDA_API_REVISION >= 39 && PDA_EVT_MIC == 17 && PDA_CHOSE_NONE == -1 && PDA_CHOSE_OTHER == -2 &&
    PDA_MIC_RATE == 16000);
/* Revision 40: the user's way of writing times and dates (the orders are dt_order_t's). */
ABI(PDA_API_REVISION >= 40 && PDA_FMT_TIME == 0 && PDA_FMT_MONTH_DAY == 6 && PDA_TS_24H == 0 &&
    PDA_TS_ORDER == 1 && PDA_TS_WEEK_START == 2);
ABI(PDA_ORDER_MDY == (int)DT_MDY && PDA_ORDER_DMY == (int)DT_DMY && PDA_ORDER_DOTS == (int)DT_DOTS &&
    PDA_ORDER_ISO == (int)DT_ISO);
/* Revision 41: Find in the app's files. */
ABI(PDA_API_REVISION >= 41 && sizeof(pda_find_target_t) == 68 && offsetof(pda_find_target_t, text) == 32 &&
    offsetof(pda_find_target_t, offset) == 64);
/* Revision 42: icons in the launcher's title row. */
ABI(PDA_API_REVISION >= 42 && sizeof(pda_title_icon_t) == 68 && offsetof(pda_title_icon_t, label) == 32 &&
    offsetof(pda_title_icon_t, text) == 56 && offsetof(pda_title_icon_t, on) == 64);
/* Revision 43: text-view markup only ({i|...}, {c|...}; ui/rich.c). */
ABI(PDA_API_REVISION >= 43);
/* Revision 44: reminders and background runs. */
ABI(PDA_API_REVISION >= 44 && PDA_EVT_REMINDER == 18 && PDA_REMINDERS == 4 && PDA_REMINDER_TEXT_MAX == 40 &&
    PDA_LAUNCH_NORMAL == 0 && PDA_LAUNCH_BACKGROUND == 1 && PDA_BACKGROUND_MIN == 15);
/* Revision 45: opening things in other apps. */
ABI(PDA_API_REVISION >= 45 && PDA_LAUNCH_OPEN == 2 && PDA_LAUNCH_SHARE == 3 && PDA_SHARE_MAX == 2048);
/* Revision 46: the app's memory. */
ABI(PDA_API_REVISION >= 46 && sizeof(pda_memory_t) == 16 && offsetof(pda_memory_t, largest) == 12);
/* Revision 47: pictures for the app's own drawing (no new types). */
ABI(PDA_API_REVISION >= 47);
/* Revision 48: logs and crash reports. */
ABI(PDA_API_REVISION >= 48 && PDA_CRASH_MAX == 4096);
/* Revision 49: playing sounds. */
ABI(PDA_API_REVISION >= 49 && PDA_EVT_PLAYED == 19);
/* Revision 50: Bluetooth LE devices. */
ABI(PDA_API_REVISION >= 50 && PDA_EVT_BLE == 20 && PDA_BLE_GONE == 5 && PDA_BLE_MAX == 244 &&
    sizeof(pda_ble_device_t) == 46 && offsetof(pda_ble_device_t, rssi) == 44);
/* Revision 51: glance cards. */
ABI(PDA_API_REVISION >= 51 && PDA_GLANCE_MAX == 80 && sizeof(pda_glance_t) == 160 &&
    offsetof(pda_glance_t, text) == 64 && offsetof(pda_glance_t, changed) == 152);
/* Revision 52: UTC time (a function only). */
ABI(PDA_API_REVISION >= 52);
/* Revision 53: music and podcasts. */
ABI(PDA_API_REVISION >= 53 && PDA_EVT_MEDIA == 21 && PDA_NET_PROGRESS == 6 && PDA_DOC_MUSIC == 4 &&
    PDA_DOC_PODCAST == 5 && PDA_DOC_AUDIOBOOK == 6 && PDA_EVT_SPEECH == 26 && PDA_SPEECH_EV_NOW == 1 &&
    PDA_SPEECH_EV_DONE == 2 && PDA_SPEECH_EV_STOPPED == 3 && PDA_SPEECH_EV_WORD == 4 && (int)SPEECH_EV_WORD == PDA_SPEECH_EV_WORD && PDA_SPEECH_PART == 480 && PDA_MEDIA_TEXT_MAX == 96 && PDA_MEDIA_FINISHED == 0x7FFFFFFF &&
    PDA_MEDIA_EV_ERROR == 4 && PDA_MEDIA_FMT_WAV == 3 && PDA_DOWNLOAD_F_RESUME == 1 &&
    sizeof(pda_media_tags_t) == 300 && offsetof(pda_media_tags_t, track) == 288 &&
    sizeof(pda_media_status_t) == 24 + 160 + 32 + 300 &&
    offsetof(pda_media_status_t, name) == 24 && offsetof(pda_media_status_t, tags) == 216);
/* Revision 54: short messages. */
ABI(PDA_API_REVISION >= 54 && PDA_EVT_TOAST == 22);
/* Revision 55: editable grids. */
ABI(PDA_API_REVISION >= 55 && PDA_CTL_GRID == 30 && PDA_GRID_CELL_MAX == UI_GRID_CELL - 1 &&
    PDA_GRID_MAX_CELLS == UI_GRID_MAX_CELLS && PDA_GRID_MAX_COLS == UI_GRID_MAX_COLS);
/* Revision 56: day timelines. */
ABI(PDA_API_REVISION >= 56 && PDA_CTL_TIMELINE == 31 && PDA_TIMELINE_MAX == UI_TL_MAX &&
    PDA_TIMELINE_TITLE_MAX == UI_TL_TITLE - 1 && PDA_TL_NOW == UI_TL_NOW &&
    PDA_TL_MOVE == UI_TL_MOVE && PDA_TL_MARK == UI_TL_MARK && PDA_TL_FIXED == UI_TL_FIXED &&
    PDA_TL_TAPPED == UI_TL_TAPPED && PDA_TL_CHOSEN == UI_TL_CHOSEN &&
    PDA_TL_MOVED == UI_TL_MOVED && PDA_TL_RESIZED == UI_TL_RESIZED);
/* Revision 57: token fields. */
ABI(PDA_API_REVISION >= 57 && PDA_CTL_TOKENS == 32 && PDA_TOKENS_MAX == UI_TOK_MAX &&
    PDA_TOKEN_MAX == UI_TOK_LEN - 1 && PDA_TOK_ADDED == UI_TOK_ADDED &&
    PDA_TOK_REMOVED == UI_TOK_REMOVED && PDA_TOK_CHOSEN == UI_TOK_CHOSEN);
/* Revision 58: step-by-step pages. */
ABI(PDA_API_REVISION >= 58 && PDA_CTL_STEPS == 33 && PDA_STEPS_MAX == UI_STEPS_MAX &&
    PDA_STEP_NEXT == 0 && PDA_STEP_BACK == 1 && PDA_STEP_DONE == 2);
/* Revision 59: folding sections. */
ABI(PDA_API_REVISION >= 59 && PDA_CTL_SECTION == 34 && PDA_SECTION_OPEN == 1 &&
    PDA_SECTION_ALONE == 2 && PDA_SECTION_NOTE_MAX == UI_SECTION_NOTE - 1);
/* Revision 60: field checks. */
ABI(PDA_API_REVISION >= 60 && PDA_CHECK_REQUIRED == UI_CHECK_REQUIRED &&
    PDA_CHECK_NUMBER == UI_CHECK_NUMBER && PDA_CHECK_LENGTH == UI_CHECK_LENGTH &&
    PDA_CHECK_EMAIL == UI_CHECK_EMAIL && PDA_PROBLEM_MAX == UI_CHECK_MSG - 1);
/* Revision 61: rich-text fields. */
ABI(PDA_API_REVISION >= 61 && PDA_CTL_F_RICH == 0x100u && PDA_FMT_BOLD == UI_FMT_BOLD &&
    PDA_FMT_ITALIC == UI_FMT_ITALIC && PDA_FMT_STRIKE == UI_FMT_STRIKE &&
    PDA_FMT_CODE == UI_FMT_CODE && PDA_FMT_HEADING == UI_FMT_HEADING &&
    PDA_FMT_LIST == UI_FMT_LIST && PDA_FMT_QUOTE == UI_FMT_QUOTE);
/* Revision 62: date ranges. */
ABI(PDA_API_REVISION >= 62 && PDA_CTL_DATE_RANGE == 35);
/* Revision 65: places for the keys. */
ABI(PDA_API_REVISION >= 65 && PDA_EVT_SPOT == 23 && sizeof(pda_key_spot_t) == 14 &&
    (int)PDA_SPOT_F_UP == (int)UI_SPOT_UP &&
    (int)PDA_SPOT_F_DOWN == (int)UI_SPOT_DOWN &&
    (int)PDA_SPOT_F_LEFT == (int)UI_SPOT_LEFT && (int)PDA_SPOT_F_RIGHT == (int)UI_SPOT_RIGHT);
/* Revision 66: games (docs/games.md). */
ABI(PDA_API_REVISION >= 66 && PDA_EVT_FRAME == 24 && sizeof(pda_box_t) == 16 &&
    sizeof(pda_sheet_info_t) == 12 && sizeof(pda_map_info_t) == 20 &&
    sizeof(pda_map_object_t) == 88 && offsetof(pda_map_object_t, x) == 64 &&
    sizeof(pda_score_t) == 24 && sizeof(pda_particle_style_t) == 12 && PDA_PAD_START == 64 &&
    PDA_TILE_FLIPS == 0xE0000000u && PDA_HIT_BOTTOM == 8 && PDA_MAP_ABOVE == -2);
/* Revision 67: tiles. */
ABI(PDA_API_REVISION >= 67 && PDA_CTL_TILES == 36 && sizeof(pda_ctl_tile_t) == 44 &&
    PDA_CTL_TILES_MAX == UI_TILES_MAX && (int)PDA_CTL_TILE_ON == (int)UI_TILE_ON &&
    (int)PDA_CTL_TILE_DIM == (int)UI_TILE_DIM && sizeof(((pda_ctl_tile_t *)0)->name) == UI_TILE_NAME &&
    sizeof(((pda_ctl_tile_t *)0)->state) == UI_TILE_STATE);
/* Revision 68: the scan dialog's kinds are os/scan_dlg.h's, its codes the camera link's */
ABI((int)PDA_SCAN_QR == (int)SCAN_QR && (int)PDA_SCAN_PRODUCT == (int)SCAN_PRODUCT);
/* Revision 69: the radio's numbers are os/radio.h's */
ABI(PDA_API_REVISION >= 69 && PDA_FEAT_RADIO == 24 && PDA_EVT_RADIO == 25 &&
    (int)PDA_RADIO_FM == (int)RADIO_FM && (int)PDA_RADIO_AM == (int)RADIO_AM &&
    (int)PDA_RADIO_SW == (int)RADIO_SW && (int)PDA_RADIO_LW == (int)RADIO_LW &&
    (int)PDA_RADIO_OFF == (int)RADIO_OFF && (int)PDA_RADIO_STARTING == (int)RADIO_STARTING &&
    (int)PDA_RADIO_TUNING == (int)RADIO_TUNING && (int)PDA_RADIO_SEEKING == (int)RADIO_SEEKING &&
    (int)PDA_RADIO_PLAYING == (int)RADIO_PLAYING && PDA_RADIO_EV_STATE == RADIO_CH_STATE &&
    PDA_RADIO_EV_TUNED == RADIO_CH_TUNED && PDA_RADIO_EV_SIGNAL == RADIO_CH_SIGNAL &&
    PDA_RADIO_EV_NAME == RADIO_CH_NAME && PDA_RADIO_EV_TEXT == RADIO_CH_TEXT &&
    PDA_RADIO_EV_ERROR == RADIO_CH_ERROR && PDA_RADIO_PRESETS_MAX == RADIO_PRESETS_MAX &&
    PDA_RADIO_NAME_MAX == RADIO_NAME_MAX && sizeof(pda_radio_status_t) == 164 &&
    sizeof(pda_radio_preset_t) == 32);
/* Revision 70: binary QR codes go into the same control */
ABI(PDA_API_REVISION >= 70 && PDA_CTL_QR == 25);
/* Revision 72: more reminders per app */
ABI(PDA_API_REVISION >= 72 && PDA_REMINDERS_MAX == 64 && PDA_REMINDERS == 4);
/* Revision 77: the screen reader */
ABI(PDA_API_REVISION >= 77 && PDA_EVT_DESCRIBE == 27 && PDA_SAY_OFF == 0 && PDA_SAY_ON == 1 &&
    PDA_SAY_TOUCH == 2);
