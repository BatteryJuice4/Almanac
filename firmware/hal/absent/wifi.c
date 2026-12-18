/* wifi.c — hal_wifi_* and hal_net_* with no Wi-Fi (docs/porting.md): the device was built without
 * it. */
#include "hal.h"

void hal_wifi_on(void) {}
void hal_wifi_off(void) {}
int hal_wifi_state(void)
{
    return HAL_WIFI_OFF;
}
void hal_wifi_scan(void) {}
int hal_wifi_networks(hal_wifi_net_t *out, int cap)
{
    (void)out;
    (void)cap;
    return 0;
}
void hal_wifi_connect(const char *ssid, const char *password)
{
    (void)ssid;
    (void)password;
}
void hal_wifi_disconnect(void) {}
bool hal_wifi_ssid(char *out, int cap)
{
    (void)out;
    (void)cap;
    return false;
}
bool hal_wifi_address(char *out, int cap)
{
    (void)out;
    (void)cap;
    return false;
}
void hal_wifi_get_time(void) {}
int64_t hal_wifi_time(void)
{
    return 0;
}

int hal_net_open(const char *host, uint16_t port, unsigned flags)
{
    (void)host;
    (void)port;
    (void)flags;
    return HAL_NET_E_NO_NET;
}
int hal_net_starttls(int h)
{
    (void)h;
    return HAL_NET_E_CLOSED;
}
int hal_net_write(int h, const void *data, int len)
{
    (void)h;
    (void)data;
    (void)len;
    return HAL_NET_E_CLOSED;
}
int hal_net_read(int h, void *buf, int cap)
{
    (void)h;
    (void)buf;
    (void)cap;
    return HAL_NET_E_CLOSED;
}
void hal_net_close(int h)
{
    (void)h;
}
int hal_net_cert(int h, uint8_t hash[32], bool *trusted)
{
    (void)h;
    (void)hash;
    (void)trusted;
    return HAL_NET_E_CLOSED;
}
int hal_net_listen(uint16_t port)
{
    (void)port;
    return HAL_NET_E_NO_NET;
}
void hal_net_unlisten(void) {}
bool hal_net_peer(int h, char *out, int cap)
{
    (void)h;
    (void)out;
    (void)cap;
    return false;
}
void hal_net_advertise(const char *name, const char *service, uint16_t port, const char *txt)
{
    (void)name;
    (void)service;
    (void)port;
    (void)txt;
}
