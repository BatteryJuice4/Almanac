#include "thermod.h"

#include <string.h>

static void send(thermod_t *m, uint8_t type, const uint8_t *p, int len)
{
    uint8_t f[CAM_FRAME_MAX];
    int n = cam_frame(type, m->seq++, p, len, f);
    if (n > 0) {
        m->hw.send(m->hw.ctx, f, n);
    }
}

static void error(thermod_t *m, uint8_t code)
{
    send(m, THERM_ERROR, &code, 1);
}

void thermod_init(thermod_t *m, const thermod_hw_t *hw, const char *sensor, int fov,
                  const char *firmware)
{
    memset(m, 0, sizeof(*m));
    m->hw = *hw;
    m->info.version = THERM_PROTO_VERSION;
    m->info.w = THERM_W;
    m->info.h = THERM_H;
    m->info.fov = (uint8_t)fov;
    strncpy(m->info.sensor, sensor, THERM_NAME_MAX);
    strncpy(m->info.firmware, firmware, THERM_NAME_MAX);
    thermod_reset(m);
}

void thermod_reset(thermod_t *m)
{
    if (m->running) {
        m->hw.sensor(m->hw.ctx, -1);
    }
    m->running = false;
    m->part = -1;
    m->rate = THERM_RATE_2;
    m->emissivity = 0.95f;
    cam_rx_init(&m->rx);
}

static void send_part(thermod_t *m, int part, uint32_t now)
{
    uint8_t out[CAM_PAYLOAD_MAX];
    int y = part * THERM_ROWS_PART;
    int n = therm_pack_part(m->frame, y, THERM_ROWS_PART, m->ambient, m->centi + y * THERM_W, out);
    send(m, THERM_FRAME, out, n);
    m->part = part;
    m->sent = now;
}

static void message(thermod_t *m, uint8_t type, const uint8_t *p, int len, uint32_t now)
{
    switch (type) {
    case THERM_HELLO: {
        uint8_t out[CAM_PAYLOAD_MAX];
        send(m, THERM_INFO, out, therm_pack_info(&m->info, out));
        break;
    }
    case THERM_START: {
        int rate = len >= 1 ? p[0] : THERM_RATE_2;
        int e = len >= 2 ? p[1] : 95;
        if (rate >= THERM_RATES || e < 10 || e > 100) {
            error(m, THERM_ERR_REQUEST);
            break;
        }
        if (!m->hw.sensor(m->hw.ctx, rate)) {
            m->running = false;
            error(m, THERM_ERR_SENSOR);
            break;
        }
        m->rate = rate;
        m->emissivity = (float)e / 100.0f;
        m->running = true;
        m->next = now;
        break;
    }
    case THERM_STOP:
        if (m->running) {
            m->hw.sensor(m->hw.ctx, -1);
        }
        m->running = false;
        m->part = -1;
        break;
    case THERM_ACK:
        if (m->part >= 0 && len >= 3 && cam_get16(p) == m->frame &&
            p[2] == m->part * THERM_ROWS_PART) {
            if (m->part + 1 < THERM_PARTS) {
                send_part(m, m->part + 1, now);
            } else {
                m->part = -1;
                m->frame++;
            }
        }
        break;
    default:
        error(m, THERM_ERR_REQUEST);
        break;
    }
}

void thermod_rx(thermod_t *m, const uint8_t *data, int len, uint32_t now)
{
    for (int i = 0; i < len; i++) {
        if (cam_rx_byte(&m->rx, data[i])) {
            message(m, m->rx.type, m->rx.payload, m->rx.len, now);
        }
    }
}

void thermod_poll(thermod_t *m, uint32_t now)
{
    if (!m->running) {
        return;
    }
    if (m->part >= 0) { /* a frame on its way */
        if (now - m->sent < THERM_ACK_MS) {
            return;
        }
        m->part = -1; /* no ACK: give it up, the next frame comes as usual */
        m->frame++;
        m->given_up++;
    }
    if ((int32_t)(now - m->next) < 0) {
        return;
    }
    float ambient;
    if (!m->hw.frame(m->hw.ctx, m->emissivity, m->to, &ambient)) {
        return;
    }
    m->next = now + (uint32_t)therm_rate_ms(m->rate);
    for (int i = 0; i < THERM_PIXELS; i++) {
        m->centi[i] = therm_centi(m->to[i]);
    }
    m->ambient = therm_centi(ambient);
    send_part(m, 0, now);
}

int32_t thermod_next_ms(const thermod_t *m, uint32_t now)
{
    if (!m->running) {
        return -1;
    }
    uint32_t at = m->part >= 0 ? m->sent + THERM_ACK_MS : m->next;
    int32_t d = (int32_t)(at - now);
    return d < 0 ? 0 : d;
}
