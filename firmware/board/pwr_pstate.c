/*
 * pwr_pstate.c — Pstate sleep with SRAM0 retained (Phase 0 smoke test; Phase 2 builds the
 * real power manager on top of this).
 *
 * In Pstate the switched core (both CPUs, bus fabric, peripherals) is powered off; only the
 * always-on domain (powman, AON timer) and SRAM bank 0 stay powered. Waking reboots through
 * main(). Data marked __persistent_data survives; everything else is re-initialized.
 *
 * Built on the Pico SDK's pico_low_power library (SDK >= 2.3). See RP2350 datasheet §6.2
 * ("Power management (POWMAN)") for the power domains and states.
 */
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "hardware/structs/powman.h"
#include "hardware/watchdog.h"
#include "pico/aon_timer.h"
#include "pico/low_power.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

#include "board.h"
#include "hal.h"
#include "sd_vol.h"

#define TAG "pwr"

#define PERSIST_MAGIC 0x50444131u /* "PDA1" */
#define PATTERN_WORDS 64

typedef struct {
    uint32_t magic;
    uint32_t sleeps; /* Pstate entries since cold boot */
    uint32_t woke;   /* set by the resume hook, cleared after reporting */
    uint32_t requested_ms;
    uint64_t sleep_at_ms; /* AON timer when sleep was entered */
    uint32_t pattern[PATTERN_WORDS];
} pwr_persist_t;

static pwr_persist_t __persistent_data(s_persist);

extern char __persistent_data_start__[], __persistent_data_end__[];

/* Results of the boot-time check (regular .bss, valid after pwr_init()). */
static bool s_woke;
static bool s_retained_ok;
static uint64_t s_slept_ms;

static uint32_t pattern_word(uint32_t i, uint32_t seed)
{
    uint32_t x = (i + 1) * 0x9E3779B9u ^ seed;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    return x;
}

/* Called by the SDK during runtime init after a wake from Pstate. */
static void on_resume(pstate_bitset_t *pstate)
{
    (void)pstate;
    s_persist.woke = 1;
}

void pwr_init(void)
{
    /* The AON timer keeps running through Pstate; start it only on a cold boot. */
    if (!aon_timer_is_running()) {
        low_power_start_aon_timer();
    }

    if (s_persist.magic != PERSIST_MAGIC) {
        /* Cold boot (the SDK zeroes persistent data unless this is a Pstate wake). */
        memset(&s_persist, 0, sizeof(s_persist));
        s_persist.magic = PERSIST_MAGIC;
        return;
    }
    if (s_persist.woke) {
        s_woke = true;
        s_persist.woke = 0;
        s_slept_ms = powman_timer_get_ms() - s_persist.sleep_at_ms;
        s_retained_ok = true;
        for (uint32_t i = 0; i < PATTERN_WORDS; i++) {
            if (s_persist.pattern[i] != pattern_word(i, s_persist.sleeps)) {
                s_retained_ok = false;
                break;
            }
        }
    }
}

bool pwr_woke_from_pstate(void)
{
    return s_woke;
}

uint32_t pwr_sleep_count(void)
{
    return s_persist.sleeps;
}

void pwr_report_boot(void)
{
    uintptr_t ps = (uintptr_t)__persistent_data_start__;
    uintptr_t pe = (uintptr_t)__persistent_data_end__;
    bool in_sram0 = ps >= SRAM_BASE && pe <= SRAM4_BASE;
    LOG_I(TAG, "persistent data 0x%08x..0x%08x (%u bytes) %s", (unsigned)ps, (unsigned)pe,
          (unsigned)(pe - ps), in_sram0 ? "in SRAM bank 0" : "NOT in SRAM bank 0");
    if (!s_woke) {
        LOG_I(TAG, "cold boot (no Pstate wake)");
        return;
    }
    LOG_I(TAG, "woke from Pstate #%lu after %llu ms (requested %lu ms)",
          (unsigned long)s_persist.sleeps, (unsigned long long)s_slept_ms,
          (unsigned long)s_persist.requested_ms);
    if (s_retained_ok) {
        LOG_I(TAG, "retained SRAM check: PASS (%d words intact)", PATTERN_WORDS);
    } else {
        LOG_E(TAG, "retained SRAM check: FAIL (pattern corrupted)");
    }
}

static volatile bool s_core1_parked;

static void park_task(void *param)
{
    (void)param;
    taskDISABLE_INTERRUPTS();
    s_core1_parked = true;
    for (;;) {
        __wfi();
    }
}

int pwr_pstate_sleep_ms(uint32_t ms)
{
    uintptr_t pe = (uintptr_t)__persistent_data_end__;
    if (pe > SRAM4_BASE) {
        LOG_E(TAG, "persistent data is not inside SRAM bank 0; refusing to sleep");
        return PICO_ERROR_INVALID_STATE;
    }
    if (ms < PICO_LOW_POWER_MIN_PSTATE_TIME_MS + 5) {
        ms = PICO_LOW_POWER_MIN_PSTATE_TIME_MS + 5;
    }

    /* Prepare the retained record. */
    s_persist.sleeps++;
    s_persist.requested_ms = ms;
    for (uint32_t i = 0; i < PATTERN_WORDS; i++) {
        s_persist.pattern[i] = pattern_word(i, s_persist.sleeps);
    }

    /* Pstate cuts the radio's SPI and core 1 (its task): power it off cleanly first. The
     * user's Wi-Fi choice is not touched; the OS starts the radio again after waking. */
    if (!wifi_pico_sleep_off()) {
        LOG_E(TAG, "the Wi-Fi radio did not turn off; not sleeping");
        return PICO_ERROR_TIMEOUT;
    }

    /* The card loses power with the rest of the board: unmount it cleanly first. */
    fs_board_lock();
    sd_vol_power_off();
    fs_board_unlock();

    LOG_I(TAG, "entering Pstate #%lu for %lu ms (SRAM0 retained); USB will disconnect",
          (unsigned long)s_persist.sleeps, (unsigned long)ms);
    stdio_flush();
    vTaskDelay(pdMS_TO_TICKS(100)); /* let USB drain the log */

    /* Park core 1 at a clean point (inside a task, interrupts masked, holding no kernel
     * locks), then stop the scheduler and reset core 1 into the bootrom so core 0 owns
     * the chip. pico_low_power must run on core 0: USB/stdio deinit asserts otherwise. */
    if (get_core_num() != 0) {
        LOG_E(TAG, "pwr_pstate_sleep_ms must be called from core 0");
        return PICO_ERROR_INVALID_STATE;
    }
    s_core1_parked = false;
    TaskHandle_t park;
    /* Affinity must be set at creation: a max-priority task started on core 0 would
     * mask core 0's interrupts and hang it. */
    if (xTaskCreateAffinitySet(park_task, "park", configMINIMAL_STACK_SIZE, NULL,
                               configMAX_PRIORITIES - 1, 1u << 1, &park) != pdPASS) {
        return PICO_ERROR_INSUFFICIENT_RESOURCES;
    }
    for (int i = 0; i < 100 && !s_core1_parked; i++) {
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    if (!s_core1_parked) {
        LOG_E(TAG, "core 1 did not park; not sleeping");
        vTaskDelete(park);
        return PICO_ERROR_TIMEOUT;
    }
    vTaskSuspendAll();
    multicore_reset_core1();

    pstate_bitset_t pstate = pstate_bitset_none();
    pstate_bitset_add(&pstate, POWMAN_POWER_DOMAIN_SRAM_BANK0);
    s_persist.sleep_at_ms = powman_timer_get_ms();
    int rc = low_power_pstate_for_ms(ms, &pstate, on_resume);

    /* Only reached on failure. Core 1 and USB are gone, so reboot cleanly; the next boot
     * reports the error code stored in a free powman scratch register. */
    powman_hw->scratch[0] = 0xE0000000u | ((uint32_t)rc & 0xFFFFu);
    watchdog_reboot(0, 0, 10);
    for (;;) {
        __wfi();
    }
    return rc;
}

int pwr_take_failed_attempt(void)
{
    uint32_t v = powman_hw->scratch[0];
    if ((v & 0xF0000000u) == 0xE0000000u) {
        powman_hw->scratch[0] = 0;
        return (int16_t)(v & 0xFFFFu);
    }
    return 0;
}
