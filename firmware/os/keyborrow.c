/* keyborrow — see keyborrow.h. */
#include "os/keyborrow.h"

#include "hal.h"
#include "os/evt.h"
#include "pda.h"
#include "ui/form.h"
#include "ui/phonebar.h"

static uint32_t s_lent; /* PDA_KEY_BIT()s */

uint16_t keyborrow_pda_key(uint16_t key)
{
    switch (key) {
    case KEY_UP:
        return PDA_KEY_UP;
    case KEY_DOWN:
        return PDA_KEY_DOWN;
    case KEY_LEFT:
        return PDA_KEY_LEFT;
    case KEY_RIGHT:
        return PDA_KEY_RIGHT;
    case KEY_APP1:
    case KEY_APP2:
    case KEY_APP3:
    case KEY_APP4:
        return (uint16_t)(PDA_KEY_APP1 + (key - KEY_APP1));
    case KEY_SOFT1:
        return PDA_KEY_SOFT1;
    case KEY_SOFT2:
        return PDA_KEY_SOFT2;
    case KEY_STAR:
        return PDA_KEY_STAR;
    case KEY_HASH:
        return PDA_KEY_HASH;
    default:
        return key >= KEY_0 && key <= KEY_9 ? (uint16_t)(PDA_KEY_0 + (key - KEY_0)) : 0;
    }
}

/* The buttons this device can lend. */
static uint32_t lendable(void)
{
    if (hal_keypad() == HAL_KEYPAD_PHONE) { /* three shortcut keys, the soft keys, the numbers */
        return PDA_KEY_BIT(PDA_KEY_APP1) | PDA_KEY_BIT(PDA_KEY_APP2) | PDA_KEY_BIT(PDA_KEY_APP3) |
               PDA_KEYS_SOFT | PDA_KEYS_NUMBERS;
    }
    return PDA_KEYS_APP;
}

uint32_t keyborrow_set(uint32_t pda_bits)
{
    s_lent = pda_bits & lendable();
    if (hal_keypad() == HAL_KEYPAD_PHONE) {
        ui_phonebar_refresh(); /* a lent soft key's name goes */
    }
    return s_lent;
}

void keyborrow_clear(void)
{
    s_lent = 0;
}

bool keyborrow_has(uint16_t key)
{
    uint16_t k = keyborrow_pda_key(key);
    /* a dialog the app opened (a prompt) has the keys as usual: typing, its soft keys */
    return k >= PDA_KEY_APP1 && ((s_lent >> k) & 1u) && !ui_modal_open();
}

uint32_t keyborrow_held(void)
{
    unsigned held = evt_keys_held();
    uint32_t out = 0;
    for (uint16_t key = 0; key < KEY_HW_COUNT && key < 32; key++) {
        if (!((held >> key) & 1u)) {
            continue;
        }
        uint16_t k = keyborrow_pda_key(key);
        if (k && (k < PDA_KEY_APP1 || ((s_lent >> k) & 1u))) {
            out |= PDA_KEY_BIT(k);
        }
    }
    return out;
}
