# Audio module and Voice Memo

Recording and playing sound through an expansion module (`docs/modules.md` item 5).
Decided by the user on 2026-12-06 (`docs/decisions.md`):

- **Both** sources: the module's own **audio module** (microphone and speaker) and the
  **camera module's microphone** (record only). One audio link serves both.
- Recordings are **WAV files, IMA ADPCM, 16 kHz mono** (about 29 MB an hour), in
  `PDA/voice/` on the card.
- **Voice Memo** app, the simulated modules, and the audio module's firmware were written
  then. **Untested on hardware**; the firmware compiles with ESP-IDF v5.5.6 (2026-12-08,
  no warnings), as does the camera module's, which answers the audio link too.
- **Memos link to recordings**: Memo Pad can record a voice note into a memo and play it
  back (a file format change agreed with the user: one Markdown link line, below).

| Part | Where |
|---|---|
| IMA ADPCM | `firmware/os/adpcm.[ch]` (pure; the PDA, the simulator and the module share it) |
| WAV files | `firmware/os/wav.[ch]` (write ours, read ours and others, repair after a power cut) |
| Link (messages) | `firmware/os/aud_proto.[ch]`, on the camera link's frames (`os/cam_proto.h`) |
| PDA service | `firmware/os/audio.[ch]` (a session the app opens with memory from its heap) |
| App | `firmware/apps/voice/` (`voice_app.c`; memo links in `voice_link.c`) |
| The module's behaviour | `modules/audio/src/audmod.[ch]` (pure C, paced by the clock) |
| The module's firmware | `modules/audio/esp32s3/` (ESP-IDF 5, Apache-2.0) |
| Simulated modules | `sim/audio_fake.c` (`exp insert audio`; `exp insert camera` gives the microphone) |
| Tests | `tests/unit/test_audio.c`, `tests/ui/voice.txt` |

## The modules

- **Audio module**: product id **0x0006** (vendor 0x0001), name "Audio Module", app
  `voice`, flags **UART + open + power only while its app runs**, **921,600 baud**, max
  current 250 mA (the amplifier's peaks into a small speaker). EEPROM image:
  `tools/mkmodid.py --vendor 1 --product 6 --ma 250 --baud 921600 --flags uart,open,apppower --name "Audio Module" --app voice -o audio.bin`
  Parts: Seeed XIAO ESP32S3, an ICS-43434 I2S microphone, a MAX98357A I2S amplifier with
  a small 8 Ω speaker, a 3.5 mm headphone jack with a switch (about $10–15 with the XIAO).
- **Camera module** (product 0x0002, `docs/camera.md`): its XIAO ESP32S3 Sense has a PDM
  microphone. Its firmware answers the audio link's messages beside its own (types never
  overlap), with `caps` = record only. Voice Memo keeps it powered while open
  (`exp_keep_on`), since the module is otherwise powered only for the Camera app.

## Sound on the link

16 kHz in both directions in version 1 (playing takes the file's rate, 4–48 kHz). Sound
travels as IMA ADPCM blocks of 256 bytes (505 samples, 31.6 ms), one block a frame:
about 8.3 KB/s, 72 % of 115,200 baud, so the audio module runs at 921,600.

## The link (`os/aud_proto.h`)

Frames are the camera link's: sync `0xAA`, length (2 bytes LE: type + seq + payload), type,
seq, payload (≤ 1000), CRC-16/CCITT-FALSE. The audio types are 0x10–0x1F (PDA → module)
and 0x90–0x9F (module → PDA), apart from the camera's (0x01–0x05, 0x81–0x86, 0xFF).

| Type | Direction | Payload | Meaning |
|---|---|---|---|
| HELLO 0x10 | PDA → | version | Who are you? (sent when the module starts, `EXP_EV_READY`) |
| RECORD 0x11 | PDA → | on, gain 0..100 | Start (BLOCKs follow) or stop recording. Gain 50 = as heard, 0 = ¼, 100 = 4× |
| PLAY 0x12 | PDA → | volume, rate u32 | Start playing; the module answers CREDIT |
| DATA 0x13 | PDA → | n u16, block (4..256 bytes) | A block to play, numbered from 0 after PLAY |
| END 0x14 | PDA → | – | No more DATA: play what is queued, then DONE |
| STOP 0x15 | PDA → | – | Stop now, drop the queue, then DONE |
| VOLUME 0x16 | PDA → | volume | While playing |
| INFO 0x90 | → PDA | version, caps, rate u32, name[24], firmware[24] | caps: 1 microphone, 2 speaker |
| BLOCK 0x91 | → PDA | n u16, peak 0..100, block (256 bytes) | A recorded block |
| CREDIT 0x92 | → PDA | last u16, free u8, played u16 | The newest DATA taken, room left (blocks), blocks played since PLAY |
| DONE 0x93 | → PDA | played u16 | Playing ended (after END or STOP) |
| ERROR 0x9F | → PDA | code, text | 1 microphone, 2 speaker, 3 bad request |

**Recording.** The module sends a BLOCK every 31.6 ms while recording. A gap in `n` means
frames were lost: the PDA fills it with silent blocks (all zero bytes decode to silence),
up to 64 of them, so the recording keeps its true length. It keeps 32 blocks (~1 s) in
memory and then appends them to the file.

**Playing (flow control).** The module holds 16 blocks (~0.5 s). The PDA may have
`free − (next − (last + 1))` blocks in flight, counting from the newest CREDIT; the module
sends a CREDIT after PLAY and after each block it starts playing. A lost DATA frame is
skipped: `last` moves past it. The position shown is `start + played × 505` samples, so
pausing (STOP) and going on starts at the block after the last one played.

## Files

- `PDA/voice/YYYY-MM-DD_HH-MM-SS.wav`, renamed by the user as they like (no `/ \ : * ? " < > |`).
- Our WAV header is 60 bytes: RIFF, `fmt ` (20 bytes: format 0x0011, 1 channel, 16000 Hz,
  8,110 bytes/s, block align 256, 4 bits, 505 samples a block), `fact` (samples), `data`.
  Any program that plays IMA ADPCM WAV plays them (checked with `file`; Audacity, VLC and
  ffmpeg read this layout).
- **Power cuts.** Blocks are appended, then the header's three sizes are patched in place
  (a new file-system mode, `HAL_FS_UPDATE`). A cut between the two leaves a header that
  is short by up to one second; `wav_info()` believes the header, and `wav_repair()` sets
  the sizes from the file's length. A header claiming more than the file holds plays what
  is there.
- **Playing other files**: mono IMA ADPCM WAV with blocks up to 2,048 bytes, and mono
  16-bit PCM WAV, 4–48 kHz (chunks such as `LIST` are skipped). The PDA re-encodes them
  into 256-byte blocks for the link. Stereo, 8-bit, MP3 and others are refused with a
  message.

## Memos

A memo links a recording with one Markdown line; the path is taken from the memos folder,
and spaces, parentheses and `%` in the file name are written `%20`, `%28`, `%29`, `%25`:

```
[Voice memo: 2026-12-06_15-30-12 (0:42)](../voice/2026-12-06_15-30-12.wav)
```

- Memo Pad ▸ Record ▸ **Record Voice Note**: saves the memo, opens Voice Memo, which
  records at once; Stop adds the link at the end of the memo and goes back to it.
- Memo Pad ▸ Record ▸ **Play Voice Note**: plays the memo's first linked recording.
- Voice Memo ▸ Record ▸ **Attach to New Memo**: a new memo holding the link.
- **Renaming** a recording in Voice Memo changes the links in every memo (and the name in
  their label). **Deleting** it leaves the links (the message says so).
- On a PC the link opens the file from any Markdown viewer that follows relative links.

## Transcripts

Almanac Desktop turns recordings into text on the PC (its Voice tab; whisper.cpp, nothing sent
anywhere) and keeps the text beside the recording: `PDA/voice/<name>.txt` for `<name>.wav`,
plain UTF-8, paragraphs split by blank lines (2026-12-18). On the device, Voice Memo:

- **Attach to New Memo** puts the text after the link, after a blank line.
- **Renaming** a recording renames its text; **deleting** one deletes its text (Desktop can make
  it again from the recording, which goes to the Trash).

`tests/ui/voicetext.txt`.

## Pins (audio module, XIAO ESP32S3)

| XIAO | GPIO | Use |
|---|---|---|
| D6 | 43 | UART TX to the PDA |
| D7 | 44 | UART RX from the PDA |
| D1 / D2 / D3 | 2 / 3 / 4 | Microphone BCLK / WS / SD (I2S0, 32-bit slots, left) |
| D0 / D10 / D4 | 1 / 9 / 5 | Amplifier BCLK / LRCLK / DIN (I2S1, 16-bit mono) |
| D5 | 6 | Amplifier SD_MODE (low = shut down) |
| D8 | 7 | Microphone power (its VDD from the pin, ~0.5 mA) |
| D9 | 8 | Headphone jack switch (low = plugged in: the amplifier stays off) |

The ESP32-S3 sleeps between blocks (tickless idle); the PDA cuts the module's 3.3 V when
Voice Memo closes, so it draws nothing then.

## Bring-up checklist (when the parts are in hand)

- [x] Compile `modules/audio/esp32s3` with ESP-IDF 5.x (`idf.py set-target esp32s3 build`):
      done 2026-12-08 with v5.5.6, no errors or warnings (a 228 KB image).
- [ ] Write the ID EEPROM (command above); plug in: Voice Memo opens, the status shows
      "Audio Module".
- [ ] UART at 921,600 baud: HELLO → INFO. If frames fail their CRC, try 460,800 (both the
      EEPROM and `PDA_BAUD`).
- [ ] Microphone: record 10 s of speech; open the WAV on a PC. Check the level (Normal
      should peak around 30–60 % on the meter at arm's length), that the left slot is the
      right one (L/R pin low), and the first block's start-up click.
- [ ] Gain: Low / Normal / High sound right; no clipping on High at 30 cm.
- [ ] Playing: our files, a 22.05 kHz PCM file, a 1024-byte-block IMA file; no gaps at
      921,600 baud (count CREDITs vs. blocks); the volume slider; the headphone jack turns
      the speaker off.
- [ ] A 30-minute recording: no lost blocks (`audio: recorded ... (0 lost)` in the log),
      the card keeps up (8 KB a second).
- [ ] Current: idle with Voice Memo open, recording, playing at mid volume. Log in
      `docs/power-log.md`. With Voice Memo closed the module is unpowered (check 0 µA).
- [ ] Camera module: its firmware (`modules/camera/esp32s3`, 2026-12-08) answers
      HELLO/RECORD from the PDM microphone (GPIO42 clock, GPIO41 data on the Sense board)
      with caps = 1; check the level and the first block on the board.

## Still to do (besides bring-up)

- Recording while the device is off (needs Phase 2's power manager and the module awake).
- A Music player for files in `PDA/music/` (decided later; MP3 would need a decoder and
  its licence checked).
- Recording with no app open (a voice note from a hardware button).
