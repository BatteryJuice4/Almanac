/*
 * radio_a2dp.c — headphones, earbuds and speakers over Classic Bluetooth (hal_bt_audio_*,
 * hal.h; docs/audio-out.md): BTstack's A2DP source with SBC, AVRCP for their buttons and
 * volume, on the CYW43439 beside the LE code in radio_bt.c.
 *
 * UNTESTED ON HARDWARE. Written against pico-sdk 2.3.1's BTstack (v1.8), after its
 * example/a2dp_source_demo.c.
 *
 * Threads: the hal_bt_audio_*() calls come from the OS task and make their BTstack calls
 * under radio_lock(); BTstack's callbacks and the send timer run in the cyw43 async context
 * on core 1, which holds that lock. The sound queue (PSRAM) has one writer (the OS task) and
 * one reader (the timer); its counts are only ever moved forward by their own side.
 *
 * Finding: an inquiry of about 5 s; Audio/Video devices (major class 4, or the Audio
 * service bit) are added after the LE scan's devices (radio_bt.c's bt_pico_found_audio).
 * Pairing: dedicated bonding, Secure Simple Pairing with no input or output ("just works",
 * as headphones have no screen); the link keys go to BTstack's flash bank like the
 * keyboard's. Using: connect (A2DP signalling, then AVRCP); while one is chosen and not
 * connected we are connectable, so headphones that reconnect to their last phone find us,
 * and we try them ourselves every 30 s.
 *
 * Sound: 48 kHz only (every A2DP sink must take it), SBC joint stereo, 16 blocks, 8
 * subbands, loudness allocation, at most bitpool 35 (about 230 kbit/s), what the sink
 * offers if less. A 10 ms timer encodes what has fallen due from the queue (silence if it is
 * short) and sends it in RTP packets as the link allows.
 */
#include <string.h>

#include "btstack.h"
#include "classic/btstack_sbc_bluedroid.h"
#include "hal.h"
#include "os/evt.h"
#include "port.h"
#include "radio.h"
#include "rp2350.h"

#define TAG "bta"

#define QUEUE       4096 /* frames, 85 ms */
#define TICK_MS     10
#define RETRY_MS    30000
#define INQUIRY_LEN 4 /* x 1.28 s */
#define BITPOOL_MAX 35
#define STORE_SIZE  1030 /* one RTP payload: SBC header byte + frames */
#define COD_AUDIO_SERVICE (1u << 21)

static uint8_t s_codec_caps[] = {
    (AVDTP_SBC_48000 << 4) | AVDTP_SBC_STEREO | AVDTP_SBC_JOINT_STEREO,
    0xFF, /* any block length, subbands and allocation */
    2, BITPOOL_MAX,
};
static uint8_t s_codec_config[4];
static uint8_t s_sdp_a2dp[150], s_sdp_avrcp_t[200], s_sdp_avrcp_c[200];

static struct {
    bool up;        /* the layers are set up */
    bool chosen;
    bd_addr_t addr; /* the chosen one */
    int state;      /* HAL_BT_AUDIO_* */
    uint16_t cid, avrcp_cid;
    uint8_t local_seid;
    bool streaming, send_waiting;
    bd_addr_t pairing;
    bool is_pairing, inquiring;
    /* sending */
    uint32_t last_ms, owed_x1000, owed, rtp;
    uint16_t store_n, max_payload;
    uint8_t store[STORE_SIZE];
    int volume;
} s;

static btstack_sbc_encoder_bluedroid_t s_enc_state;
static const btstack_sbc_encoder_t *s_enc;
static btstack_timer_source_t s_tick, s_retry;
static btstack_packet_callback_registration_t s_hci_reg;

static int16_t PORT_BIG("bta") s_queue[QUEUE * 2];
static volatile uint32_t s_head, s_tail, s_played;

void bt_pico_found_audio(const hal_bt_dev_t *d); /* radio_bt.c */
void bt_pico_scan_done(void);

static void post(int ev, int value)
{
    evt_post_ctl(EVT_BT, (unsigned)ev, value);
}

static void set_state(int st)
{
    if (st != s.state) {
        s.state = st;
        post(HAL_BT_EV_AUDIO, st);
    }
}

/* ---- Sending ------------------------------------------------------------------------------- */

static void send_store(void)
{
    uint16_t frame = s_enc->sbc_buffer_length(&s_enc_state);
    if (!s.store_n || !frame) {
        return;
    }
    uint8_t frames = (uint8_t)(s.store_n / frame);
    s.store[0] = frames;
    a2dp_source_stream_send_media_payload_rtp(s.cid, s.local_seid, 0, s.rtp, s.store,
                                              (uint16_t)(s.store_n + 1));
    s.rtp += (uint32_t)frames * s_enc->num_audio_frames(&s_enc_state);
    s.store_n = 0;
    s.send_waiting = false;
}

/* Encodes what has fallen due into the store, taking it from the queue. */
static void encode_due(void)
{
    unsigned per = s_enc->num_audio_frames(&s_enc_state); /* 128 at 16 blocks x 8 subbands */
    uint16_t frame = s_enc->sbc_buffer_length(&s_enc_state);
    int16_t pcm[128 * 2];
    while (s.owed >= per && per <= 128 && s.store_n + frame <= s.max_payload) {
        uint32_t have = s_head - s_tail, n = have < per ? have : per;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t at = (s_tail + i) % QUEUE;
            pcm[i * 2] = s_queue[at * 2];
            pcm[i * 2 + 1] = s_queue[at * 2 + 1];
        }
        memset(pcm + n * 2, 0, (per - n) * 2 * sizeof(int16_t));
        s_tail += n;
        s_played += n;
        s_enc->encode_signed_16(&s_enc_state, pcm, s.store + 1 + s.store_n);
        s.store_n += frame;
        s.owed -= per;
    }
}

static void tick(btstack_timer_source_t *t)
{
    btstack_run_loop_set_timer(t, TICK_MS);
    btstack_run_loop_add_timer(t);
    uint32_t now = btstack_run_loop_get_time_ms();
    s.owed_x1000 += (now - s.last_ms) * HAL_AOUT_RATE;
    s.last_ms = now;
    s.owed += s.owed_x1000 / 1000;
    s.owed_x1000 %= 1000;
    if (s.owed > QUEUE) {
        s.owed = QUEUE; /* a long stall: don't rush to catch up */
    }
    bool room_before = QUEUE - (s_head - s_tail) >= QUEUE / 2;
    if (!s.send_waiting) {
        encode_due();
        if (s.store_n + s_enc->sbc_buffer_length(&s_enc_state) > s.max_payload) {
            s.send_waiting = true;
            a2dp_source_stream_endpoint_request_can_send_now(s.cid, s.local_seid);
        }
    }
    if (!room_before && QUEUE - (s_head - s_tail) >= QUEUE / 2) {
        post(HAL_BT_EV_AUDIO_ROOM, 0);
    }
}

static void stream_running(bool on)
{
    btstack_run_loop_remove_timer(&s_tick);
    s.streaming = on;
    if (on) {
        s.max_payload = (uint16_t)btstack_min(a2dp_max_media_payload_size(s.cid, s.local_seid),
                                              STORE_SIZE - 1);
        s.store_n = 0;
        s.send_waiting = false;
        s.owed = s.owed_x1000 = 0;
        s.last_ms = btstack_run_loop_get_time_ms();
        btstack_run_loop_set_timer_handler(&s_tick, tick);
        btstack_run_loop_set_timer(&s_tick, TICK_MS);
        btstack_run_loop_add_timer(&s_tick);
    }
}

/* ---- Connecting ------------------------------------------------------------------------------ */

static void try_connect(void)
{
    if (!s.chosen || s.cid || hal_bt_state() == HAL_BT_OFF) {
        return;
    }
    if (a2dp_source_establish_stream(s.addr, &s.cid) == ERROR_CODE_SUCCESS) {
        set_state(HAL_BT_AUDIO_CONNECTING);
    } else {
        s.cid = 0;
    }
}

static void retry(btstack_timer_source_t *t)
{
    (void)t;
    if (s.chosen && !s.cid) {
        try_connect();
    }
    if (s.chosen && s.state != HAL_BT_AUDIO_CONNECTED && s.state != HAL_BT_AUDIO_PLAYING) {
        btstack_run_loop_set_timer(&s_retry, RETRY_MS);
        btstack_run_loop_add_timer(&s_retry);
    }
}

static void waiting(void)
{
    stream_running(false);
    s.cid = 0;
    s.avrcp_cid = 0;
    set_state(s.chosen ? HAL_BT_AUDIO_WAITING : HAL_BT_AUDIO_NONE);
    gap_connectable_control(s.chosen ? 1 : 0);
    if (s.chosen) {
        btstack_run_loop_remove_timer(&s_retry);
        btstack_run_loop_set_timer_handler(&s_retry, retry);
        btstack_run_loop_set_timer(&s_retry, RETRY_MS);
        btstack_run_loop_add_timer(&s_retry);
    }
}

/* ---- BTstack's events -------------------------------------------------------------------- */

static void a2dp_handler(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_A2DP_META) {
        return;
    }
    bd_addr_t addr;
    switch (hci_event_a2dp_meta_get_subevent_code(packet)) {
    case A2DP_SUBEVENT_SIGNALING_CONNECTION_ESTABLISHED:
        a2dp_subevent_signaling_connection_established_get_bd_addr(packet, addr);
        if (a2dp_subevent_signaling_connection_established_get_status(packet)) {
            LOG_W(TAG, "could not connect");
            waiting();
        } else if (!s.chosen || memcmp(addr, s.addr, 6) != 0) {
            /* a remembered one that isn't chosen: not now */
            a2dp_source_disconnect(a2dp_subevent_signaling_connection_established_get_a2dp_cid(packet));
        } else {
            s.cid = a2dp_subevent_signaling_connection_established_get_a2dp_cid(packet);
        }
        break;
    case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_SBC_CONFIGURATION: {
        uint8_t mode = a2dp_subevent_signaling_media_codec_sbc_configuration_get_channel_mode(packet);
        uint8_t bp = a2dp_subevent_signaling_media_codec_sbc_configuration_get_max_bitpool_value(packet);
        btstack_sbc_channel_mode_t cm = mode == AVDTP_CHANNEL_MODE_STEREO ? SBC_CHANNEL_MODE_STEREO
                                      : mode == AVDTP_CHANNEL_MODE_MONO   ? SBC_CHANNEL_MODE_MONO
                                      : mode == AVDTP_CHANNEL_MODE_DUAL_CHANNEL
                                          ? SBC_CHANNEL_MODE_DUAL_CHANNEL
                                          : SBC_CHANNEL_MODE_JOINT_STEREO;
        s_enc = btstack_sbc_encoder_bluedroid_init_instance(&s_enc_state);
        s_enc->configure(
            &s_enc_state, SBC_MODE_STANDARD,
            a2dp_subevent_signaling_media_codec_sbc_configuration_get_block_length(packet),
            a2dp_subevent_signaling_media_codec_sbc_configuration_get_subbands(packet),
            (btstack_sbc_allocation_method_t)(
                a2dp_subevent_signaling_media_codec_sbc_configuration_get_allocation_method(packet) -
                1),
            a2dp_subevent_signaling_media_codec_sbc_configuration_get_sampling_frequency(packet),
            bp < BITPOOL_MAX ? bp : BITPOOL_MAX, cm);
        break;
    }
    case A2DP_SUBEVENT_STREAM_ESTABLISHED:
        if (a2dp_subevent_stream_established_get_status(packet)) {
            LOG_W(TAG, "no stream");
            a2dp_source_disconnect(s.cid);
            break;
        }
        a2dp_subevent_stream_established_get_bd_addr(packet, addr);
        s.cid = a2dp_subevent_stream_established_get_a2dp_cid(packet);
        btstack_run_loop_remove_timer(&s_retry);
        gap_connectable_control(0);
        set_state(HAL_BT_AUDIO_CONNECTED);
        avrcp_connect(addr, &s.avrcp_cid);
        LOG_I(TAG, "connected");
        break;
    case A2DP_SUBEVENT_STREAM_STARTED:
        stream_running(true);
        set_state(HAL_BT_AUDIO_PLAYING);
        break;
    case A2DP_SUBEVENT_STREAMING_CAN_SEND_MEDIA_PACKET_NOW:
        send_store();
        break;
    case A2DP_SUBEVENT_STREAM_SUSPENDED:
        stream_running(false);
        if (s.state == HAL_BT_AUDIO_PLAYING) {
            set_state(HAL_BT_AUDIO_CONNECTED);
        }
        break;
    case A2DP_SUBEVENT_STREAM_RELEASED:
        stream_running(false);
        break;
    case A2DP_SUBEVENT_SIGNALING_CONNECTION_RELEASED:
        LOG_I(TAG, "disconnected");
        waiting();
        break;
    default:
        break;
    }
}

static void avrcp_handler(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_AVRCP_META) {
        return;
    }
    switch (packet[2]) {
    case AVRCP_SUBEVENT_CONNECTION_ESTABLISHED:
        if (avrcp_subevent_connection_established_get_status(packet) == ERROR_CODE_SUCCESS) {
            s.avrcp_cid = avrcp_subevent_connection_established_get_avrcp_cid(packet);
            avrcp_controller_set_absolute_volume(s.avrcp_cid, (uint8_t)(s.volume * 127 / 100));
        } else {
            s.avrcp_cid = 0;
        }
        break;
    case AVRCP_SUBEVENT_CONNECTION_RELEASED:
        s.avrcp_cid = 0;
        break;
    default:
        break;
    }
}

static void avrcp_target_handler(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (type != HCI_EVENT_PACKET || hci_event_packet_get_type(packet) != HCI_EVENT_AVRCP_META ||
        packet[2] != AVRCP_SUBEVENT_OPERATION ||
        !avrcp_subevent_operation_get_button_pressed(packet)) {
        return;
    }
    int key = 0;
    switch (avrcp_subevent_operation_get_operation_id(packet)) {
    case AVRCP_OPERATION_ID_PLAY:
        key = HAL_AOUT_KEY_PLAY;
        break;
    case AVRCP_OPERATION_ID_PAUSE:
    case AVRCP_OPERATION_ID_STOP:
        key = HAL_AOUT_KEY_PAUSE;
        break;
    case AVRCP_OPERATION_ID_FORWARD:
        key = HAL_AOUT_KEY_NEXT;
        break;
    case AVRCP_OPERATION_ID_BACKWARD:
        key = HAL_AOUT_KEY_PREV;
        break;
    default:
        break;
    }
    if (key) {
        post(HAL_BT_EV_AUDIO_KEY, key);
    }
}

static void hci_handler(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    (void)channel;
    (void)size;
    if (type != HCI_EVENT_PACKET) {
        return;
    }
    switch (hci_event_packet_get_type(packet)) {
    case GAP_EVENT_INQUIRY_RESULT: {
        uint32_t cod = gap_event_inquiry_result_get_class_of_device(packet);
        if (((cod >> 8) & 0x1F) != 0x04 && !(cod & COD_AUDIO_SERVICE)) {
            break;
        }
        hal_bt_dev_t d;
        memset(&d, 0, sizeof(d));
        bd_addr_t a;
        gap_event_inquiry_result_get_bd_addr(packet, a);
        memcpy(d.addr, a, 6);
        d.audio = true;
        d.rssi = gap_event_inquiry_result_get_rssi_available(packet)
                     ? (int8_t)gap_event_inquiry_result_get_rssi(packet)
                     : -80;
        if (gap_event_inquiry_result_get_name_available(packet)) {
            int n = gap_event_inquiry_result_get_name_len(packet);
            n = n < HAL_BT_NAME_MAX ? n : HAL_BT_NAME_MAX;
            memcpy(d.name, gap_event_inquiry_result_get_name(packet), (size_t)n);
            d.name[n] = 0;
        }
        bt_pico_found_audio(&d);
        break;
    }
    case GAP_EVENT_INQUIRY_COMPLETE:
        if (s.inquiring) {
            s.inquiring = false;
            bt_pico_scan_done();
        }
        break;
    case GAP_EVENT_DEDICATED_BONDING_COMPLETED:
        if (s.is_pairing) {
            s.is_pairing = false;
            uint8_t st = gap_event_dedicated_bonding_completed_get_status(packet);
            LOG_I(TAG, "pairing %s", st ? "failed" : "done");
            post(HAL_BT_EV_AUDIO_PAIRED, st ? HAL_BT_E_FAILED : HAL_BT_OK);
        }
        break;
    default:
        break;
    }
}

/* ---- radio_bt.c --------------------------------------------------------------------------- */

/* Under radio_lock, from bt_pico_stack_init(). */
void a2dp_pico_init(void)
{
    if (!port_big_ok(s_queue, sizeof(s_queue))) {
        LOG_E(TAG, "no PSRAM: no Bluetooth headphones");
        return;
    }
    s.volume = s.volume ? s.volume : 70;
    sdp_init();
    a2dp_source_init();
    a2dp_source_register_packet_handler(a2dp_handler);
    avdtp_stream_endpoint_t *ep = a2dp_source_create_stream_endpoint(
        AVDTP_AUDIO, AVDTP_CODEC_SBC, s_codec_caps, sizeof(s_codec_caps), s_codec_config,
        sizeof(s_codec_config));
    if (!ep) {
        LOG_E(TAG, "no room for the stream endpoint");
        return;
    }
    avdtp_set_preferred_sampling_frequency(ep, HAL_AOUT_RATE);
    s.local_seid = avdtp_local_seid(ep);
    avrcp_init();
    avrcp_register_packet_handler(avrcp_handler);
    avrcp_target_init();
    avrcp_target_register_packet_handler(avrcp_target_handler);
    avrcp_controller_init();
    avrcp_controller_register_packet_handler(avrcp_handler);

    a2dp_source_create_sdp_record(s_sdp_a2dp, sdp_create_service_record_handle(),
                                  AVDTP_SOURCE_FEATURE_MASK_PLAYER, NULL, NULL);
    sdp_register_service(s_sdp_a2dp);
    avrcp_target_create_sdp_record(s_sdp_avrcp_t, sdp_create_service_record_handle(),
                                   AVRCP_FEATURE_MASK_CATEGORY_PLAYER_OR_RECORDER, NULL, NULL);
    sdp_register_service(s_sdp_avrcp_t);
    avrcp_controller_create_sdp_record(s_sdp_avrcp_c, sdp_create_service_record_handle(),
                                       AVRCP_FEATURE_MASK_CATEGORY_MONITOR_OR_AMPLIFIER, NULL,
                                       NULL);
    sdp_register_service(s_sdp_avrcp_c);

    gap_set_class_of_device(0x5A020C); /* phone (smartphone), audio/telephony/... services */
    gap_ssp_set_io_capability(SSP_IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    gap_ssp_set_auto_accept(1);
    gap_set_bondable_mode(1);
    gap_discoverable_control(0);
    gap_connectable_control(0);
    s_hci_reg.callback = hci_handler;
    hci_add_event_handler(&s_hci_reg);
    s.up = true;
}

/* Under radio_lock: Bluetooth is ready (connect the chosen one) or going off. */
void a2dp_pico_ready(void)
{
    if (s.up && s.chosen) {
        try_connect();
        waiting();
        if (s.cid) {
            set_state(HAL_BT_AUDIO_CONNECTING);
        }
    }
}

void a2dp_pico_off(void)
{
    btstack_run_loop_remove_timer(&s_retry);
    stream_running(false);
    s.cid = s.avrcp_cid = 0;
    s.inquiring = s.is_pairing = false;
    set_state(s.chosen ? HAL_BT_AUDIO_WAITING : HAL_BT_AUDIO_NONE);
}

/* ---- hal.h ---------------------------------------------------------------------------------- */

void hal_bt_audio_scan(void)
{
    if (!s.up || hal_bt_state() != HAL_BT_READY || !radio_lock()) {
        post(HAL_BT_EV_SCAN, 0);
        return;
    }
    s.inquiring = gap_inquiry_start(INQUIRY_LEN) == ERROR_CODE_SUCCESS;
    radio_unlock();
    if (!s.inquiring) {
        post(HAL_BT_EV_SCAN, 0);
    }
}

void hal_bt_audio_pair(const hal_bt_dev_t *dev)
{
    if (!s.up || !dev || hal_bt_state() == HAL_BT_OFF || !radio_lock()) {
        post(HAL_BT_EV_AUDIO_PAIRED, HAL_BT_E_NO_RADIO);
        return;
    }
    memcpy(s.pairing, dev->addr, 6);
    s.is_pairing = gap_dedicated_bonding(s.pairing, 0) == ERROR_CODE_SUCCESS;
    radio_unlock();
    if (!s.is_pairing) {
        post(HAL_BT_EV_AUDIO_PAIRED, HAL_BT_E_FAILED);
    }
}

void hal_bt_audio_use(const hal_bt_dev_t *dev)
{
    if (!s.up) {
        return;
    }
    bool locked = radio_lock();
    bool same = dev && s.chosen && memcmp(dev->addr, s.addr, 6) == 0;
    if (!same) {
        if (s.cid) {
            a2dp_source_disconnect(s.cid); /* then RELEASED */
        }
        s.chosen = dev != NULL;
        if (dev) {
            memcpy(s.addr, dev->addr, 6);
        }
        if (locked) {
            waiting();
            try_connect();
        }
    }
    if (locked) {
        radio_unlock();
    }
}

void hal_bt_audio_forget(const hal_bt_dev_t *dev)
{
    if (!dev || !radio_lock()) {
        return;
    }
    bd_addr_t a;
    memcpy(a, dev->addr, 6);
    gap_drop_link_key_for_bd_addr(a);
    radio_unlock();
}

int hal_bt_audio_state(void)
{
    return s.state;
}

bool hal_bt_audio_start(void)
{
    if (s.state != HAL_BT_AUDIO_CONNECTED && s.state != HAL_BT_AUDIO_PLAYING) {
        return false;
    }
    s_head = s_tail = 0;
    s_played = 0;
    if (s.state == HAL_BT_AUDIO_PLAYING || !radio_lock()) {
        return s.state == HAL_BT_AUDIO_PLAYING;
    }
    bool ok = a2dp_source_start_stream(s.cid, s.local_seid) == ERROR_CODE_SUCCESS;
    radio_unlock();
    return ok; /* PLAYING when it has started */
}

int hal_bt_audio_room(void)
{
    if (s.state != HAL_BT_AUDIO_CONNECTED && s.state != HAL_BT_AUDIO_PLAYING) {
        return 0;
    }
    return (int)(QUEUE - (s_head - s_tail));
}

int hal_bt_audio_write(const int16_t *lr, int frames)
{
    int room = hal_bt_audio_room(), n = frames < room ? frames : room;
    if (n <= 0) {
        return 0;
    }
    uint32_t head = s_head;
    for (int i = 0; i < n; i++) {
        uint32_t at = (head + (uint32_t)i) % QUEUE;
        s_queue[at * 2] = lr[i * 2];
        s_queue[at * 2 + 1] = lr[i * 2 + 1];
    }
    s_head = head + (uint32_t)n;
    return n;
}

uint32_t hal_bt_audio_played(void)
{
    return s_played;
}

void hal_bt_audio_stop(void)
{
    if (s.state != HAL_BT_AUDIO_PLAYING || !radio_lock()) {
        return;
    }
    a2dp_source_pause_stream(s.cid, s.local_seid);
    stream_running(false);
    radio_unlock();
    set_state(HAL_BT_AUDIO_CONNECTED);
}

void hal_bt_audio_volume(int volume)
{
    s.volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    if (s.avrcp_cid && radio_lock()) {
        avrcp_controller_set_absolute_volume(s.avrcp_cid, (uint8_t)(s.volume * 127 / 100));
        radio_unlock();
    }
}
