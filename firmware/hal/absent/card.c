/* card.c — the /sd volume with no card socket: never there (docs/porting.md): the device was built
 * without it. */
#include "drivers/card.h"
#include "hal.h"

void sd_vol_init(void) {}
bool sd_vol_available(void)
{
    return false;
}
int sd_vol_begin(void)
{
    return HAL_FS_ENOVOL;
}
void sd_vol_end(void) {}
void sd_vol_power_off(void) {}
int sd_vol_share(bool share)
{
    return share ? HAL_FS_ENOVOL : 0;
}
bool sd_vol_block_io(bool write, uint32_t lba, void *buf, uint32_t count)
{
    (void)write;
    (void)lba;
    (void)buf;
    (void)count;
    return false;
}
bool sd_vol_block_sync(void)
{
    return false;
}
uint32_t sd_vol_sectors(void)
{
    return 0;
}
bool sd_vol_card_in(void)
{
    return false;
}
