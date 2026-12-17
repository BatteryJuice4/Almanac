/* bt.c — hal_bt_* with no Bluetooth (docs/porting.md): the device was built without it. */
#include "hal.h"

void hal_bt_on(const char *name)
{
    (void)name;
}
void hal_bt_off(void) {}
int hal_bt_state(void)
{
    return HAL_BT_OFF;
}
void hal_bt_scan(bool pda_only)
{
    (void)pda_only;
}
int hal_bt_devices(hal_bt_dev_t *out, int cap)
{
    (void)out;
    (void)cap;
    return 0;
}
uint8_t *hal_bt_beam_buffer(void)
{
    return NULL;
}
bool hal_bt_beam_send(const hal_bt_dev_t *to, int len)
{
    (void)to;
    (void)len;
    return false;
}
const uint8_t *hal_bt_beam_received(int *len)
{
    *len = 0;
    return NULL;
}
void hal_bt_beam_done(void) {}
bool hal_bt_address(uint8_t addr[6], uint8_t *addr_type)
{
    (void)addr;
    (void)addr_type;
    return false;
}
void hal_bt_kbd_use(const hal_bt_dev_t *kb)
{
    (void)kb;
}
void hal_bt_kbd_pair(const hal_bt_dev_t *kb)
{
    (void)kb;
}
void hal_bt_kbd_cancel(void) {}
void hal_bt_kbd_forget(void) {}
int hal_bt_kbd_state(void)
{
    return HAL_BT_KBD_NONE;
}
uint32_t hal_bt_passkey(void)
{
    return 0;
}
bool hal_bt_kbd_device(hal_bt_dev_t *out)
{
    (void)out;
    return false;
}
void hal_bt_phone_use(const hal_bt_dev_t *phone)
{
    (void)phone;
}
void hal_bt_phone_pair(bool on)
{
    (void)on;
}
void hal_bt_phone_forget(void) {}
int hal_bt_phone_state(void)
{
    return HAL_BT_PHONE_NONE;
}
bool hal_bt_phone_device(hal_bt_dev_t *out)
{
    (void)out;
    return false;
}
uint8_t *hal_bt_link_request(int *len)
{
    *len = 0;
    return NULL;
}
void hal_bt_link_reply(int len)
{
    (void)len;
}
bool hal_bt_gatt_connect(const hal_bt_dev_t *dev)
{
    (void)dev;
    return false;
}
void hal_bt_gatt_disconnect(void) {}
bool hal_bt_gatt_read(const uint8_t svc[16], const uint8_t chr[16])
{
    (void)svc;
    (void)chr;
    return false;
}
bool hal_bt_gatt_write(const uint8_t svc[16], const uint8_t chr[16], const uint8_t *data, int len,
                       bool response)
{
    (void)svc;
    (void)chr;
    (void)data;
    (void)len;
    (void)response;
    return false;
}
bool hal_bt_gatt_subscribe(const uint8_t svc[16], const uint8_t chr[16], bool on)
{
    (void)svc;
    (void)chr;
    (void)on;
    return false;
}
int hal_bt_gatt_value(uint8_t *out, int cap, uint8_t chr[16])
{
    (void)out;
    (void)cap;
    (void)chr;
    return -1;
}

/* Headphones (HAL_VERSION 5): none without a radio. */
void hal_bt_audio_scan(void) {}
void hal_bt_audio_pair(const hal_bt_dev_t *dev)
{
    (void)dev;
}
void hal_bt_audio_use(const hal_bt_dev_t *dev)
{
    (void)dev;
}
void hal_bt_audio_forget(const hal_bt_dev_t *dev)
{
    (void)dev;
}
int hal_bt_audio_state(void)
{
    return HAL_BT_AUDIO_NONE;
}
bool hal_bt_audio_start(void)
{
    return false;
}
int hal_bt_audio_room(void)
{
    return 0;
}
int hal_bt_audio_write(const int16_t *lr, int frames)
{
    (void)lr;
    (void)frames;
    return 0;
}
uint32_t hal_bt_audio_played(void)
{
    return 0;
}
void hal_bt_audio_stop(void)
{
}
void hal_bt_audio_volume(int volume)
{
    (void)volume;
}
