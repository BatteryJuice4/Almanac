#include "os/thermal.h"

#include <string.h>

#include "hal.h"
#include "os/part.h"

typedef struct {
    thermal_listener_t fn;
    cam_rx_t rx;
    uint8_t seq;
    bool ready;
    therm_info_t info;
    uint32_t hello_at;
    int error;
    unsigned dropped;
    uint16_t building_no;
    uint8_t got; /* parts of building_no received (bit per part) */
    int16_t building[THERM_PIXELS];
    bool have;
    uint16_t done_no;
    int16_t ambient;
    int16_t done[THERM_PIXELS];
} therm_t;

static therm_t *s;

size_t thermal_mem_size(void)
{
    return sizeof(therm_t);
}

static void send(uint8_t type, const uint8_t *p, int len)
{
    uint8_t f[16];
    int n = cam_frame(type, ++s->seq, p, len, f);
    if (n > 0) {
        part_uart_write(PDA_FEAT_THERMAL, f, n);
    }
}

static void hello(uint32_t now)
{
    uint8_t v = THERM_PROTO_VERSION;
    send(THERM_HELLO, &v, 1);
    s->hello_at = now;
}

void thermal_open(void *mem, size_t cap, thermal_listener_t fn, uint32_t now)
{
    if (cap < sizeof(therm_t)) {
        s = NULL;
        return;
    }
    s = mem;
    memset(s, 0, sizeof(*s));
    s->fn = fn;
    cam_rx_init(&s->rx);
    hello(now);
}

void thermal_close(void)
{
    if (s) {
        send(THERM_STOP, NULL, 0);
        s = NULL;
    }
}

bool thermal_ready(void)
{
    return s && s->ready;
}

const therm_info_t *thermal_info(void)
{
    return s && s->ready ? &s->info : NULL;
}

bool thermal_start(int rate, int emissivity_pct)
{
    if (!s || !s->ready || rate < 0 || rate >= THERM_RATES || emissivity_pct < 10 ||
        emissivity_pct > 100) {
        return false;
    }
    uint8_t p[2] = {(uint8_t)rate, (uint8_t)emissivity_pct};
    s->error = 0;
    send(THERM_START, p, 2);
    return true;
}

void thermal_stop(void)
{
    if (s) {
        send(THERM_STOP, NULL, 0);
    }
}

const int16_t *thermal_frame(int16_t *ambient, uint16_t *number)
{
    if (!s || !s->have) {
        return NULL;
    }
    if (ambient) {
        *ambient = s->ambient;
    }
    if (number) {
        *number = s->done_no;
    }
    return s->done;
}

int thermal_error(void)
{
    return s ? s->error : 0;
}

unsigned thermal_dropped(void)
{
    return s ? s->dropped : 0;
}

static void part(const uint8_t *p, int len)
{
    therm_part_t t;
    if (!therm_unpack_part(p, len, &t) || t.y % THERM_ROWS_PART || t.rows != THERM_ROWS_PART) {
        s->dropped++;
        return;
    }
    if (t.frame != s->building_no || !s->got) {
        if (s->got) {
            s->dropped++; /* the last one never got all its parts */
        }
        s->building_no = t.frame;
        s->got = 0;
    }
    for (int i = 0; i < t.rows * THERM_W; i++) {
        s->building[t.y * THERM_W + i] = (int16_t)cam_get16(t.temp + 2 * i);
    }
    uint8_t ack[3];
    cam_put16(ack, t.frame);
    ack[2] = t.y;
    send(THERM_ACK, ack, 3); /* the next part may come */
    s->got |= (uint8_t)(1u << (t.y / THERM_ROWS_PART));
    if (s->got == (1u << THERM_PARTS) - 1) {
        memcpy(s->done, s->building, sizeof(s->done));
        s->done_no = t.frame;
        s->ambient = t.ambient;
        s->have = true;
        s->got = 0;
        s->fn(THERMAL_EV_FRAME);
    }
}

static void message(uint8_t type, const uint8_t *p, int len)
{
    switch (type) {
    case THERM_INFO:
        if (therm_unpack_info(p, len, &s->info)) {
            bool first = !s->ready;
            s->ready = true;
            if (first) {
                s->fn(THERMAL_EV_INFO);
            }
        }
        break;
    case THERM_FRAME:
        part(p, len);
        break;
    case THERM_ERROR:
        s->error = len >= 1 ? p[0] : THERM_ERR_REQUEST;
        s->fn(THERMAL_EV_ERROR);
        break;
    default:
        break;
    }
}

void thermal_handle(const evt_t *e)
{
    if (!s || !part_news(e) || e->ctl.id != HAL_EXP_EV_UART) {
        return;
    }
    uint8_t buf[256];
    int n;
    while (s && (n = part_uart_read(PDA_FEAT_THERMAL, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n && s; i++) {
            if (cam_rx_byte(&s->rx, buf[i])) {
                message(s->rx.type, s->rx.payload, s->rx.len);
            }
        }
    }
}

void thermal_tick(uint32_t now)
{
    if (s && !s->ready && now - s->hello_at >= THERM_HELLO_MS) {
        hello(now);
    }
}
