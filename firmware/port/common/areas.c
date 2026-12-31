/*
 * areas.c — the OS's big buffers (hal.h, "App memory"), in the port's big, slow memory
 * (PORT_BIG: PSRAM). port_big_ok() says whether a buffer is really there, so a missing or
 * dead chip gives size 0 instead of a fault, and what needed it says so. Sizes:
 * hal/psram_sizes.h, by the device's PDA_PSRAM_MB.
 */
#include "hal.h"
#include "port.h"
#include "psram_sizes.h"
#include "ui/fb.h"

#define AREA(fn, name, bytes)                                                                      \
    void *fn(size_t *size)                                                                         \
    {                                                                                              \
        static uint64_t PORT_BIG(name) area[(bytes) / 8u];                                         \
        *size = port_big_ok(area, sizeof(area)) ? sizeof(area) : 0;                                \
        return area;                                                                               \
    }

AREA(hal_app_heap, "app", PSRAM_APP_HEAP_BYTES)
AREA(hal_lua_arena, "lua", PSRAM_LUA_HEAP_BYTES)
AREA(hal_pkg_area, "pkg", PSRAM_PKG_AREA_BYTES)
AREA(hal_index_cache, "idx", PSRAM_IDX_AREA_BYTES)
AREA(hal_words_area, "words", PSRAM_WORDS_AREA_BYTES)
AREA(hal_kanji_area, "kanji", HAL_KANJI_AREA_BYTES)
AREA(hal_nfc_area, "nfc", HAL_NFC_AREA_BYTES)
AREA(hal_mail_area, "mail", HAL_MAIL_AREA_BYTES)
AREA(hal_cell_area, "cell", HAL_CELL_AREA_BYTES)
AREA(hal_linknet_area, "linknet", HAL_LINKNET_AREA_BYTES)
AREA(hal_tpl_area, "templates", HAL_TPL_AREA_BYTES)
AREA(hal_wxwatch_area, "wxwatch", HAL_WXWATCH_AREA_BYTES)
AREA(hal_fwupd_area, "fwupd", HAL_FWUPD_AREA_BYTES)
AREA(hal_clip_area, "clip", HAL_CLIP_AREA_BYTES)
AREA(hal_ctl_area, "ctl", HAL_CTL_AREA_BYTES)
AREA(hal_macro_area, "macro", HAL_MACRO_AREA_BYTES)
AREA(hal_sched_area, "sched", HAL_SCHED_AREA_BYTES)
AREA(hal_volbar_area, "volbar", HAL_VOLBAR_AREA_BYTES)
AREA(hal_tr_area, "tr", HAL_TR_AREA_BYTES)
AREA(hal_handoff_area, "handoff", HAL_HANDOFF_BYTES)
AREA(hal_media_area, "media", HAL_MEDIA_AREA_BYTES)
AREA(hal_alert_area, "alert", HAL_ALERT_AREA_BYTES)

void *hal_ui_save_area(size_t *size)
{
    static uint8_t PORT_BIG("ui") area[2u * UI_APP_MAX_H * HAL_LCD_MAX_WIDTH / 2u];
    *size = port_big_ok(area, sizeof(area)) ? sizeof(area) : 0;
    return *size ? area : NULL;
}

uint8_t *hal_irda_buffer(void)
{
#if PDA_HAS_IRDA
    static uint64_t PORT_BIG("irda") area[HAL_IRDA_BEAM_MAX / 8u];
    return port_big_ok(area, sizeof(area)) ? (uint8_t *)area : NULL;
#else
    return NULL;
#endif
}
