/* aout.c — no built-in sound output: no codec, speaker or jack (firmware/parts.cmake). */
#include "hal.h"

int hal_aout_caps(void)
{
    return 0;
}
bool hal_aout_jack_in(void)
{
    return false;
}
bool hal_aout_start(int where)
{
    (void)where;
    return false;
}
int hal_aout_room(void)
{
    return 0;
}
int hal_aout_write(const int16_t *lr, int frames)
{
    (void)lr;
    (void)frames;
    return 0;
}
uint32_t hal_aout_played(void)
{
    return 0;
}
void hal_aout_volume(int volume)
{
    (void)volume;
}
void hal_aout_stop(void)
{
}
