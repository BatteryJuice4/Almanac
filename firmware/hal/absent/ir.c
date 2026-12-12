/* ir.c — hal_ir_* with no infrared remote control (docs/porting.md): the device was built without
 * it. */
#include "hal.h"

bool hal_ir_send(const hal_ir_code_t *code)
{
    (void)code;
    return false;
}
bool hal_ir_busy(void)
{
    return false;
}
void hal_ir_learn(bool on)
{
    (void)on;
}
int hal_ir_learned(hal_ir_code_t *out)
{
    out->count = 0;
    return 0;
}
