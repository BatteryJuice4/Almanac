/*
 * net_pico.c — hal_net_* on the device (hal.h "Network connections").
 *
 * Placeholder until Mail's step 6 (docs/mail.md): lwIP altcp_tls on mbedTLS, with the
 * trusted roots in flash. Until then every connection fails with "no network", so Mail
 * says Wi-Fi is not connected instead of hanging.
 */
#include "hal.h"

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
