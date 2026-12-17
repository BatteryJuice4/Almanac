/*
 * btstack_config.h — BTstack settings for Bluetooth Low Energy (port/rp2350/radio_bt.c).
 *
 * BLE for beams, keyboards, the phone and apps' devices; Classic since HAL_VERSION 5 for
 * headphones (A2DP source + AVRCP, radio_a2dp.c). Small buffers: they sit in SRAM, which is
 * kept for fast data (docs/decisions.md).
 */
#ifndef PDA_BTSTACK_CONFIG_H
#define PDA_BTSTACK_CONFIG_H

/* Roles */
#define ENABLE_LE_PERIPHERAL /* found by other PDAs; receives beams */
#define ENABLE_LE_CENTRAL    /* finds other PDAs; sends beams */
#define ENABLE_LE_SECURE_CONNECTIONS
#define ENABLE_MICRO_ECC_FOR_LE_SECURE_CONNECTIONS
#define ENABLE_SOFTWARE_AES128
#define ENABLE_LE_DATA_LENGTH_EXTENSION
#define ENABLE_LE_PRIVACY_ADDRESS_RESOLUTION /* keyboards with private addresses reconnect */
#ifndef ENABLE_CLASSIC /* pico_btstack_classic defines it too */
#define ENABLE_CLASSIC /* headphones (A2DP) */
#endif

/* Logging: errors only (each level costs flash) */
#define ENABLE_LOG_ERROR
#define ENABLE_PRINTF_HEXDUMP /* required by the SDK's hci_dump_embedded_stdout.c (unused) */

/* Sizes */
#define MAX_NR_HCI_CONNECTIONS        4 /* keyboard + phone + beam + headphones */
#define MAX_NR_GATT_CLIENTS           2
#define MAX_NR_SM_LOOKUP_ENTRIES      3
#define MAX_NR_WHITELIST_ENTRIES      4
#define MAX_NR_LE_DEVICE_DB_ENTRIES   8
#define MAX_NR_CONTROLLER_ACL_BUFFERS 3
#define MAX_NR_CONTROLLER_SCO_PACKETS 0
#define MAX_ATT_DB_SIZE               512
#define NVM_NUM_DEVICE_DB_ENTRIES     8 /* bonded devices (keyboard, phone) */
#define NVM_NUM_LINK_KEYS             8 /* headphones (Classic) */
/* Classic: one pair of headphones (A2DP signalling + media, AVRCP target + controller) */
#define MAX_NR_L2CAP_CHANNELS             6
#define MAX_NR_L2CAP_SERVICES             4
#define MAX_NR_AVDTP_STREAM_ENDPOINTS     1
#define MAX_NR_AVDTP_CONNECTIONS          1
#define MAX_NR_AVRCP_CONNECTIONS          1
#define MAX_NR_SERVICE_RECORD_ITEMS       3
#define MAX_NR_RFCOMM_MULTIPLEXERS        0
#define MAX_NR_RFCOMM_SERVICES            0
#define MAX_NR_RFCOMM_CHANNELS            0
#define MAX_NR_BTSTACK_LINK_KEY_DB_MEMORY_ENTRIES 2
#define MAX_NR_BNEP_SERVICES              0
#define MAX_NR_BNEP_CHANNELS              0
#define MAX_NR_HFP_CONNECTIONS            0
#define MAX_NR_HIDS_CLIENTS               0
#define MAX_NR_HID_HOST_CONNECTIONS       0

/* HCI buffers: 251-byte LE data length + headers */
#define HCI_OUTGOING_PRE_BUFFER_SIZE 4
#define HCI_ACL_PAYLOAD_SIZE         (255 + 4)
#define HCI_ACL_CHUNK_SIZE_ALIGNMENT 4
#define ENABLE_HCI_CONTROLLER_TO_HOST_FLOW_CONTROL
#define HCI_HOST_ACL_PACKET_LEN (255 + 4)
#define HCI_HOST_ACL_PACKET_NUM 3
#define HCI_HOST_SCO_PACKET_LEN 0
#define HCI_HOST_SCO_PACKET_NUM 0

/* Platform */
#define HAVE_EMBEDDED_TIME_MS
#define HAVE_ASSERT
#define HCI_RESET_RESEND_TIMEOUT_MS 1000

#endif /* PDA_BTSTACK_CONFIG_H */
