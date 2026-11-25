/*
 * nfc_pico.c — the NFC HAL on the board. The ST25R3916B driver comes with the parts and
 * its pins (Phase 12; pins need the user's OK, CLAUDE.md §6). Until then the board has
 * no NFC: every call says so, and the NFC app explains it.
 */
#include "hal.h"

bool hal_nfc_present(void)
{
    return false;
}

int hal_nfc_poll(unsigned techs, hal_nfc_target_t *out)
{
    (void)techs;
    (void)out;
    return HAL_NFC_E_NOCHIP;
}

int hal_nfc_transceive(const uint8_t *tx, int tx_bits, uint8_t *rx, int rx_cap, unsigned flags,
                       int timeout_ms)
{
    (void)tx;
    (void)tx_bits;
    (void)rx;
    (void)rx_cap;
    (void)flags;
    (void)timeout_ms;
    return HAL_NFC_E_NOCHIP;
}

bool hal_nfc_listen(const hal_nfc_target_t *as, hal_nfc_responder_t fn, void *ctx)
{
    (void)as;
    (void)fn;
    (void)ctx;
    return false;
}

void hal_nfc_off(void)
{
}

void hal_nfc_set_wake(bool on)
{
    (void)on;
}
