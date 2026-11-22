# Meshtastic module — the UART bridge protocol (version 1)

The Meshtastic module (Seeed XIAO nRF52840 + Wio-SX1262; RAK4631 as an alternative) runs
Meshtastic's firmware with a small bridge added. The bridge talks to the PDA over the
expansion UART with this protocol, so no Meshtastic code or protobufs are in the PDA
firmware (GPL-3.0 stays on the module: `docs/decisions.md` 2026-11-21, `docs/licensing.md`).
The PDA side is `os/mesh.c` (protocol, message store) and `apps/mesh` (the client).

ID EEPROM: vendor 0x0001, product 0x0001, flags UART + INT + open app, UART 115200 baud,
app `mesh` (`docs/expansion.md`).

## Frames

UART 115200 baud, 8N1, no flow control. Every message is one frame:

| Bytes | Field |
|---|---|
| 1 | sync `0xAA` |
| 2 | length L, little-endian: bytes of type + seq + payload (2 to 514) |
| 1 | type |
| 1 | seq: the sender's counter; a reply carries the request's seq |
| L − 2 | payload (at most 512 bytes) |
| 2 | CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF), little-endian, over length, type, seq and payload |

A receiver that sees a bad CRC or an impossible length drops bytes up to the next `0xAA`
and goes on. Numbers are little-endian. Strings in fixed fields are UTF-8, NUL-padded;
a text at the end of a payload runs to its end (no NUL).

## Messages

PDA → module:

| Type | Name | Payload | Answer |
|---|---|---|---|
| 0x01 | HELLO | u8 protocol version (1) | INFO |
| 0x02 | SEND_TEXT | u32 to (0xFFFFFFFF = everyone on the channel), u8 channel index, u8 want_ack, text (≤ 200 bytes) | ACCEPTED, later DELIVERY |
| 0x03 | GET_NODES | — | NODE ×n, then NODES_END |
| 0x10 | GOT | u32 packet id | — (the module forgets that TEXT) |

Module → PDA:

| Type | Name | Payload |
|---|---|---|
| 0x81 | INFO | u8 protocol version, u32 own node number, char short_name[5], char long_name[40], char firmware[16], char channel_name[12], u8 region code (Meshtastic's RegionCode value) |
| 0x82 | ACCEPTED | u32 packet id (seq = the SEND_TEXT's) |
| 0x83 | NODE | u32 node number, char short_name[5], char long_name[40], u32 last heard (UTC seconds, 0 = unknown), i8 SNR (dB), u8 hops away (0xFF = unknown), u8 battery % (0xFF = unknown) |
| 0x84 | DELIVERY | u32 packet id, u8 status (0 delivered/acknowledged, 1 no acknowledgement, 2 failed) |
| 0x85 | NODES_END | u16 count |
| 0x90 | TEXT | u32 packet id, u32 from, u32 to, u8 channel, u32 receive time (UTC seconds, 0 = unknown), i8 SNR, text |
| 0x91 | NODE_UPDATE | as NODE: a node was heard or changed |
| 0xFF | ERROR | u8 code (1 bad request, 2 busy, 3 too long, 4 radio not ready), the failed request's seq in the header |

## Behaviour

- After power-up the module sends INFO by itself once it is ready, and again in answer to
  HELLO. The PDA sends HELLO (and GET_NODES) when the module becomes ready, and again when
  the Mesh app opens without having had INFO.
- **Received texts are kept on the module until the PDA answers GOT** for their packet
  id. The module sends each unanswered TEXT again every 2 s (with a new seq) while the
  UART is up, keeps at least 32 of them, and pulls EXP_INT low while any are waiting, so a
  sleeping PDA wakes for them.
- The PDA stores texts on the card (`/sd/PDA/mesh/messages.jsonl`, one JSON object per
  line: `{"id":"8a3f12c0","from":"!a1b2c3d4","to":"^all","ch":0,"time":1795000000,
  "text":".."}`, with `"out":true` for sent ones and `"name"` holding the other node's name when known; a later `{"ack":"8a3f12c0","status":0}`
  line records a sent text's delivery; node ids in Meshtastic's `!hex` style, `^all` for
  everyone), so it answers GOT once a text is saved, and ignores a
  TEXT whose packet id it already has.
- Packet ids come from Meshtastic (u32, random); node numbers are Meshtastic's.
