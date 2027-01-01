# Cellular module: text messages (SMS)

Module idea 9 of `docs/modules.md`. Plug it in, put a SIM card in it, and the **Messages**
app sends and receives text messages. Text messages only: no mobile data, and
calls only on a phone whose modem is wired to its earpiece and microphone (`docs/phone.md` "Calls"), or on Rev 1 and
later through the slot's PCM lines to the Almanac's own microphone and speakers (`docs/expansion.md`, 2026-12-31).

Status (2026-12-07): **done in the simulator**; the module's hardware is not designed yet
and nothing here has run on a real modem. Figures marked *(check)* come from memory of
the datasheets and must be checked before the schematic.

## Hardware

| Part | Notes |
|---|---|
| **SIMCom A7670** LTE Cat-1 modem (the regional variant: A7670E Europe, A7670SA Latin America/Australia, A7670G global *(check the variant list)*) | Speaks AT commands on a UART; SMS on every network that has LTE. Cat-1 rather than the LTE-M/NB-IoT parts named first in `docs/modules.md` (SIM7080G, nRF9151): SMS over LTE-M depends on the carrier, Cat-1 works with an ordinary phone SIM |
| Nano-SIM holder | With the SIM's ESD protection |
| Its own buck-boost from **VBAT** | The modem draws peaks of ~2 A while transmitting *(check)*; EXP_3V3 cannot give that. A load switch on its input, enabled by the module's EXP_3V3, so the modem is truly off when Cellular is off |
| Level shifters (1.8 V modem I/O ↔ 3.3 V) | The A7670's UART is 1.8 V *(check)*. From EXP_3V3: the ID EEPROM's `max_ma` is 20 |
| 24AA02 ID EEPROM | Product **0x000A**, flags UART + INT + "power only while its app runs" (bit 4), 115,200 baud |
| Main + diversity antenna (or one, if the variant allows) | A flex antenna inside the module's case |

**No MCU on the module**: the PDA speaks the modem's documented AT commands itself, as it
does with the GPS and the fingerprint reader. The modem's **RI** line goes to the
expansion connector's INT, so a text arriving wakes the PDA.

## What the PDA does (`os/cell.c`)

One AT command at a time, on the expansion UART. At start (after "RDY" or "AT" answering):

```
ATE0                         no echo
AT+CMEE=1                    numbered errors
AT+CPIN?                     the SIM: READY, SIM PIN, SIM PUK, or none (+CME ERROR: 10)
AT+CMGF=0                    PDU mode: we code the messages ourselves (os/sms_pdu.c)
AT+CPMS="SM","SM","SM"       texts are kept on the SIM
AT+CNMI=2,1,0,0,0            a new text: +CMTI: "SM",<slot> (and a pulse on RI)
AT+CREG=1, AT+CEREG=1        registration changes reported (+CREG: n / +CEREG: n)
AT+CIREG=1, AT+CIREG?        IMS (VoLTE) registration (+CIREGU: n; 3GPP TS 27.007 8.71): cell_volte()
AT+COPS=3,0                  the operator by its long name
AT+CREG?, AT+CEREG?, AT+COPS?, AT+CSQ, AT+CPMS?
```

- **Receiving.** `+CMTI` gives a slot; `AT+CMGR=<slot>` reads its PDU, which is decoded
  (`sms_decode_deliver`), saved to the card, and only then deleted from the SIM
  (`AT+CMGD`). So nothing is lost if the PDA restarts or the card is out: unsaved texts
  stay on the SIM and are found again at the next start (`AT+CPMS?` says how many, then
  the slots are read).
- **Long texts** come in parts (a concatenation header, 8-bit reference). Each part is
  left on the SIM until all have come; then they are read in order, joined, saved as one
  text and deleted. Parts whose others never come stay on the SIM and never block other
  texts. Up to 3 long texts can be in progress at once.
- **Sending.** `AT+CMGS=<length>`, the modem's `> ` prompt, the PDU in hex, Ctrl-Z; then
  `+CMGS: <ref>` and OK. Long texts go in up to 8 parts. A text that fits the GSM 7-bit
  alphabet (with its extension table) takes 160 characters a part (153 when split);
  anything else goes as UCS-2, 70 (67). One text is sent at a time; a refusal (`+CMS
  ERROR`) or no answer in 60 s marks it failed.
- **The network.** The state shown is from `+CREG`/`+CEREG` (home, roaming, searching,
  denied), the operator from `AT+COPS?`, the signal from `AT+CSQ` (0–31 → 0–4 bars,
  `cell_bars_of_csq`). While Messages is open the signal is asked for every 30 s.
- **The PIN.** If the SIM wants one, Messages asks for it (`AT+CPIN="..."`); a wrong one
  is reported and asked again. A blocked SIM (PUK) must be unblocked in a phone: the PUK
  is not asked for here, so a mistake cannot lock the card for good.
- **Turning off.** `AT+CPOF` (so the modem leaves the network properly), then the power.

### SMS coding (`os/sms_pdu.c`)

From 3GPP TS 23.040 (the message layout) and TS 23.038 (the GSM 7-bit alphabet and its
extension table; UCS-2). Text is UTF-8 on our side. SMS-SUBMIT with the SIM's own service
centre ("00" first), international numbers when they start with "+"; SMS-DELIVER with
alphanumeric senders ("Bank"), the service centre's time stamp (with its time zone) and
the concatenation header. Characters outside UCS-2 (emoji) go as UTF-16 surrogate pairs,
two units each, and are joined again when received (most phones do the same; a very old
phone may show two boxes). Tests: `tests/unit/test_sms.c`.

**Longer than 8 parts** (user, 2026-12-20): Messages sends the message as several texts in a
row, each numbered "(1/3) " in front and split after a space near its end (`sms_pieces`,
`sms_piece`; `cell_send_long`), after asking. Up to `CELL_LONG_MAX` (3,500 bytes) and
`SMS_PIECES_MAX` (20) texts. Each is saved as it goes out; if one fails, it and the ones after
it are saved as failed, for Send Again. `tests/ui/msglong.txt`.

## Saved texts: `PDA/sms/messages.jsonl`

One JSON line per text, in the order they arrived or were sent:

```json
{"num":"+447700900123","time":1796634005,"unread":true,"text":"Are we still on?"}
{"num":"+447700900123","time":1796634060,"out":true,"text":"Yes, see you there."}
{"num":"+447700900222","time":1796634100,"out":true,"failed":true,"text":"Hello"}
```

Reading a text puts spaces in the place of its `"unread":true,`, so the rest of the file is not
written again. The app's list of conversations is kept in `PDA/.index/texts.idx`
(`os/dbindex.h`, only a cache).

`num` is the other side (a number, or a sender's name for texts from companies), `time`
UTC seconds (the service centre's time for texts received; the PDA's clock if that is
clearly wrong), `unread` only on received texts not yet seen, `out` on texts sent from
here, `failed` on those the network refused. Unknown keys are ignored when read. Opening
a conversation rewrites the file without its `unread` marks (through `fs_writer_t`, so a
power cut leaves the old file or the new one). The file is an open format a PC can read;
Almanac Desktop does not sync it yet.

## The Messages app (`apps/messages`)

- **The list:** one row per conversation, newest first; unread ones in bold with a dot;
  the last text and its time (or date). The line above shows the operator and bars, or
  what is wrong ("No SIM card", "Cellular is off"...). **New** offers the Address Book's
  phones ("Okafor, Ben (Mobile) +44 7700 900456") or "Type a number..."; **Turn On /
  Turn Off** switches Cellular.
- **Names:** a number that matches one of a contact's phones, written either way
  (+44 7700 900123 and 07700 900123 match on their last 9 digits), shows the contact's
  name, in the list and in the conversation. Address Book is read once for the numbers
  not seen yet and the answers kept while the app runs. Private contacts are never used
  (as in Mail). The new-text alert shows the contact's name too (2026-12-20: `cell_set_names`,
  Address Book's `address_who`, as calls do).
- **A conversation:** as in Mesh, the newest at the bottom, mine indented to the right
  with "not sent" on a failed one, a field and **Send** (also the Enter stroke). Texts
  from a sender's name cannot be answered ("From: Bank (no replies)", Send off). Under the
  field, while something is written: the characters left in the text, or how many texts it
  makes and what is left in the last ("2 texts, 34 left"; `sms_parts`).
- **Deleting** (2026-12-20): hold a conversation in the list for Delete Conversation, or a text
  for Delete Text (beside Copy Text and Select Text...). The texts go to the Trash
  (`apps/messages/msg_log.c`, kind `texts`: the log's own lines in
  `PDA/trash/<time>-texts.jsonl`) and a message offers Undo; Put Back in Trash merges them
  into the log again by time. Both write the whole log again (fs_writer_t).
- **Send Again** on a text that was not sent: it goes again, and the failed copy leaves the log.
- **Options:** Turn Cellular On/Off, SIM PIN..., Turn Alerts On/Off.
- **Alerts:** a text that arrives while Messages is closed shows an alert with the sender
  and the text, **Read** opens Messages; on the lock screen it says only "A new text
  message." Alerts can be turned off (`cell.alert`); the texts are saved either way.
- Without the module the saved texts can still be read.

Settings keys: `cell.on` (off by default), `cell.alert` (on by default).

## Power

- **Cellular is off by default**, and the modem is then fully unpowered (EXP_3V3 off,
  the module's load switch off).
- **While Cellular is on, the modem stays on while the PDA is off**, registered on the
  network, so texts arrive; RI wakes the PDA through the module INT. The OS keeps the
  module powered across the restart that waking from Pstate causes
  (`exp_keep_on_from_boot`, before `exp_init`). An idle LTE modem with paging (DRX) draws
  roughly **1–3 mA** from VBAT *(check the A7670's sleep figures; AT+CSCLK and its DTR
  pin can lower them)*: ten times the PDA's own sleep budget (§3, 0.3 mA), so with
  Cellular on the battery lasts days, not weeks. This must be measured with the PPK II
  and logged in `docs/power-log.md` when the module exists (§3 rule 7).
- Waking on RI needs Phase 2 (Pstate with powman wake on the expansion INT, GP2).

## Simulator and tests

- `sim/cell_fake.c`: a modem answering the AT commands above, with a SIM (optional PIN,
  blocked after three wrong ones), a network, a signal, 20 message slots and a record of
  what was sent. Script commands in `sim/README.md` (`exp insert cellular`, `cell ...`).
- `tests/unit/test_sms.c` (coding), `tests/unit/test_cell.c` (the service against the
  fake modem: PIN, texts waiting at start, long texts, network changes, sending, refusals,
  a text crossing a send, off and on, no SIM, a modem that stops answering, unplugging),
  `tests/ui/messages.txt` (the app, mono and color).

## Still to do

- The module's schematic (A7670 variant, power, level shifters, SIM holder, antenna) and
  its PCB, with the sleep current measured.
- Sync of `PDA/sms/` with Almanac Desktop (read-only view first).
- Certification and carriers: `docs/licensing.md`.
