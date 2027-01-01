# Sound output: the built-in speaker, a headphone jack and Bluetooth headphones

Decided by the user on 2026-12-16 (`docs/decisions.md`): a codec with a headphone output **and**
a small built-in speaker, on **Rev 1 only** (Rev 0 has no free pins and keeps the audio module);
**Classic Bluetooth audio** (A2DP) for headphones, earbuds and speakers now, on the RP2350 + RM2;
when several outputs are there, **the newest wins** and the user can pick another.

Untested on hardware: no board has the codec yet, and BTstack's Classic Bluetooth has not run on
the RM2 here.

## Outputs

| Output | What | Where in the code |
|---|---|---|
| Module | the audio module's speaker (its own jack included), over its link | `os/audio.c` (as before) |
| Speaker | the built-in speaker, through the codec | `hal_aout_*`, part `audio_tlv320dac3100` |
| Headphones | the built-in jack, through the codec; plugging in is seen by the codec | the same |
| Bluetooth | paired headphones, earbuds or a speaker (A2DP sink) | `hal_bt_audio_*`, `port/rp2350/radio_bt.c` |

`os/aout.c` keeps the outputs there now in the order they came, newest first. The one in use is
the newest, unless the user picked one (Settings ▸ Sounds ▸ Sound Output, or holding the
launcher's Sounds button): a pick lasts until the outputs change again (something connected
or plugged in, or the picked one going away). Unplugging or disconnecting moves the sound back to
the next one, as on a phone. The choice is not kept over a restart.

Everything that plays a file goes through `os/audio.c` (Voice Memo, Memo Pad's voice notes,
`pda_play` for card apps). With the module in use, files go over the module's link as before; with
any other output the PDA decodes them itself (IMA ADPCM or 16-bit PCM, `os/wav.c`, `os/adpcm.c`),
converts them to **48 kHz 16-bit stereo** (`os/resample.c`: linear interpolation; recordings are
16 kHz) and writes them to the output a block at a time when it has room (`EVT_AOUT`). Moving the
output while playing stops the sound (the app hears that it ended); it does not jump across.

**System sounds** (taps, messages, alarms: `os/sounds.c`) stay on the buzzer and the vibration
motor, so an alarm still rings with headphones in.

### Alerts on the speaker (2026-12-28)
An alert may also be a recording (a WAV file, `os/alertwav.c`): it plays on the output in use, and only when
alerts are on the speaker; on a buzzer the sound's tune stands in. Which sound plays, for which app or caller:
`docs/alert-sounds.md`.

**Rev 1 has no buzzer (user, 2026-12-28)**, and a later device may have one again, so the
firmware takes either, or both:

- **Where tones can play:** `hal_tone_outs()` says what the device has, `HAL_TONE_BUZZER` (a
  `buzzer_pwm` part) and `HAL_TONE_SPEAKER` (the codec, once it answered). `PDA_FEAT_SOUND`
  ("Alert sounds") is there with either.
- **The tone player** (`port/common/tones.c`, the same task that times the buzzer) makes each tone
  on the speaker as samples: a sine at 48 kHz with 2 ms fades so it never clicks, at most about
  21 ms written ahead so the motor keeps in step and a stop is quick. It holds the codec only
  while a row plays and always uses the **speaker**, so an alarm rings with headphones in.
- **The choice:** `sound.out` (os/sounds.h). Settings ▸ Sounds shows **"Alerts: Buzzer /
  Speaker" only on a device with both**; with one of them there is nothing to choose and it is
  used. The buzzer at first.
- **With an app's sound playing on the codec** (`aout_busy()`): an alarm or a call stops it, as
  when headphones are pulled (the app hears it paused); a message, a beep or a key tick is not
  heard over it (the motor still shakes). An app starting to play takes the codec back:
  `aout_start()` calls `hal_tones_free()`. Bluetooth playing leaves the codec free.
- **Volume:** alarms and calls at 90, the rest at the Speaker line's volume, never under 30.
- **Tests:** `tests/port/test_aout.c` (tones made, heard, let go, the codec freed),
  `tests/ui/sounds.txt` (a device with both, with only the speaker; the simulator's
  `part without buzzer` and `tones on`).
- Untested on hardware. Rev 1's draft device file gets the codec part with its pins (the
  processor block).

`PDA_FEAT_SPEAKER` (`pda_feature`) is there when any output is: the built-in codec is a built-in
part with the feature; Bluetooth headphones count while connected. No `pda.h` change: apps play
with `pda_play` as before, and the sound goes where the user wants it.

## The codec (Rev 1)

**Changed 2026-12-31 (user): the TLV320AIC3110 and a microphone.** Rev 1 and the final device record as well as
play, so calls don't depend on a module's microphone (which wouldn't be near the mouth). TI's **TLV320AIC3110**
(SLAS647C, LCSC C544363, about $2.57; none at LCSC on 2026-12-31, plenty at other sellers) is the DAC3101 with a
mono ADC and a microphone amplifier, in the same QFN-32 with the same pins except four: 4 is DOUT (the recording,
to the processor as `I2S_DOUT`), 13-15 are MIC1LP, MIC1RP, MIC1LM. The radio keeps 13/14 (MIC1LP reaches the left
output mixer, MIC1RP the right: still stereo), and a **headset's microphone** (the jack's sleeve, already biased for
headset detection) goes into MIC1LM through 1 µF. The **built-in microphone** is a TDK **T3902** PDM MEMS microphone
(DS-000357, LCSC C3171752, about $1.56; bottom port, 64 dBA SNR) on the board's front at the bottom edge, beside the
USB-C, wired to the processor (`MIC_CLK`, `MIC_DATA`: PIO on an RP2350B, the I2S peripheral's PDM input on an
ESP32), powered from the codec's switched rail; a duct in the back shell leads to a pinhole in the bottom face
(`hardware/rev1/mech.py` MIC). Why not into the codec: its three inputs are taken (radio left and right, the
headset), and its own digital-microphone input shares DIN with the speakers. **No earpiece** (user): a call is on
the speakers (speakerphone), a wired headset or Bluetooth, so the software needs an echo canceller for
speakerphone; the microphone is 3.5 mm from the right grille. Call audio from a cellular module comes over the
slot as PCM (`docs/expansion.md`, pins 25-28). Still to write: the driver's recording side (the ADC's registers,
page 1 / registers 46-48 and page 0 / registers 81-86), the PDM decoder and the PCM bridge, once the chip is chosen.
The playback registers are the DAC3101's, so `AOUT_DAC3101` still describes Rev 1's playback.

**Changed 2026-12-25 (user): the TLV320DAC3101, with two speakers.** The speakers go on the bottom edge, one
either side of the centred USB-C, where a hand doesn't cover them. **The part (2026-12-28):** Xinghuaxin
2015BOXCF-2P1.25 (LCSC C49247025), 8 Ω 1 W in a 20 × 15 × 4.2 mm box, openings on a long side facing a duct to the
grille, plugged into Molex PicoBlade sockets (J102, J103; `hardware/rev1/mech.py`). TI's **TLV320DAC3101** (SLAS666B) is the same
chip with a **stereo** class-D amplifier (two 1.29 W BTL drivers into 8 Ω), the same headphone driver and jack
detection, in the same 5 x 5 mm QFN-32. It is cheaper and easier to buy (LCSC C2651664, $1.78, about 11,800 in
stock, against the DAC3100's $1.88 and 329). The register map is the same plus the right driver's registers
(page 1 / registers 32 D6, 39 and 43). The driver handles both (`dac3100_set_chip`, `AOUT_DAC3101` in a device's
`pins.h`). **Not a pin-for-pin swap:** the speaker pins differ (SPLP/SPLM, SPRP/SPRM, and a supply pair for each
side), so Rev 1's schematic is drawn for the DAC3101. The text below was written for the DAC3100; the rest of it
holds for both.

**The jack (user, 2026-12-25):** on the bottom edge near the left corner, about 10 mm in from the side, beside
the left speaker grille: the cable leads down into a pocket, away from the side keys on the right, and hangs
straight as the FM radio's antenna (`docs/radio.md`). The final board only; Rev 0 has no codec and no jack.

**TI TLV320DAC3100** (SLAS671C): stereo DAC, a headphone driver with headset detection, a 1.3 W
mono class-D speaker amplifier; I2C control (address 0x18), I2S audio in. About **$2.50-3.50**
(to check on JLCPCB), plus a small 8 Ω speaker (about $1) and a 3.5 mm jack with its switch: over
the $1 line of CLAUDE.md §2, chosen by the user knowing that.

- Supplies (§4.3): AVDD and HPVDD 2.7-3.6 V (3V3), IOVDD 1.1-3.6 V (3V3), SPKVDD 2.7-5.5 V (the
  battery; never below AVDD), **DVDD 1.65-1.95 V: a 1.8 V regulator of its own**. Power-up order
  (§6.3.1): SPKVDD, IOVDD, DVDD, then AVDD and HPVDD; RESET held low while DVDD comes up
  (§6.3.2). The whole codec is on a switched rail, off unless playing or a jack must be watched.
- Clocks: no MCLK. The PLL runs from BCLK (P0/R4 D3-D2 = 01, Table 6-35); the HAL always plays
  48 kHz, 16-bit stereo I2S, so BCLK = 1.536 MHz; P = 1, R = 2, J = 32, D = 0 gives 98.304 MHz
  (80-110 MHz, R × J = 64, §6.3.11.1); NDAC 8, MDAC 2, DOSR 128 (DOSR × fS = 6.144 MHz < 6.2 MHz;
  MDAC × DOSR / 32 = 8 = PRB_P1's resource class). PLL_CLK is ready about 10 ms after power-up.
- Output: DAC to the mixers (P1/R35), headphones HPL/HPR (P1/R31, R36/R37, R40/R41) or the
  class-D speaker (P1/R32, R38, R42); volume by the DAC's digital volume (P0/R65-66,
  0.5 dB steps).
- Jack: headset detection (P0/R67 D7, debounce D4-D2), insertion on INT1 (P0/R48 D7) routed to
  GPIO1 (P0/R51 = 0b0101 << 2) into an MCU pin; the state in P0/R46 D4, the sticky flag in P0/R44
  D4 (cleared when read). Detection needs AVDD up (< 20 µA): the codec stays powered while the
  device is on, so the jack is watched, and its switch is cut when the device turns off (§3 power
  rules; to measure). Its debounce timer is set to the internal oscillator (P3/R16 D7 = 0): it
  resets to MCLK, which never runs here.
- Pins (to choose with the Rev 1 schematic, asked first): I2S BCLK, WCLK, DIN (PIO), the codec's
  RESET, its GPIO1 interrupt, the rail's enable; I2C on the shared bus.
- The register sequences live in our MIT driver repository `tlv320dac3100-driver`
  (`third_party/`, its host test `tests/unit/test_dac3100.c`); the dividers are worked out by
  `dac3100_clocks()` within the limits above. The glue is the part `audio_tlv320dac3100`
  (`drivers/audio_tlv320dac3100.c`, tested on the PC by `tests/port/test_aout.c`) on `hal/port.h`,
  with I2S output added to `port.h` (`port_i2s_*`, `HAL_VERSION` 5): on the RP2350 a PIO program
  (`port/rp2350/i2s_out.pio`) fed by two chained DMA channels, each half of a 512-frame ring
  refilled in its interrupt from a 2048-frame queue in PSRAM. The class-D gain (12 dB) and the
  volume curve are to tune with the speaker; BCLK comes from a fractional divider (some jitter
  for the codec's PLL: to check). No device has the part yet: Rev 1's pins come with its
  schematic.

## Bluetooth audio

Headphones, earbuds and speakers use Classic Bluetooth's A2DP with the SBC codec (LE Audio is
newer and, as far as we know, the CYW43439 cannot do it: to check in Infineon's datasheet). The
RM2's CYW43439 does Classic Bluetooth and BTstack has A2DP, AVRCP and an SBC encoder; the Pico
SDK's BTstack licence covers it through the RM2 (`docs/licensing.md`).

- Settings ▸ Bluetooth: **Look** finds Almanacs and keyboards (LE) and then headphones (a
  Classic inquiry of about 5 s); devices marked "Sound" pair with a tap (Secure Simple Pairing,
  no code to type). Up to four are remembered, in the settings `bt.audio1`..`bt.audio4` (address,
  type, name), one in use at a time, chosen on the **Sound:** row; **Forget...** lists every paired
  device. While the chosen one is not connected the Almanac is connectable (so headphones that
  reconnect to their last phone find it) and tries them itself every 30 s (to measure).
- Sound: 48 kHz only (every A2DP sink must take it), stereo, SBC with 16 blocks and 8 subbands at
  bitpool 35 at most (about 230 kbit/s), encoded on core 1 every 10 ms from an 85 ms queue in PSRAM
  (`port/rp2350/radio_a2dp.c`). Encoding time on core 1: to measure.
- The headphones' buttons (AVRCP): play/pause, next, previous; volume changes sent as the
  output's volume. Play/pause comes to the app as `EVT_AOUT` (Voice Memo pauses).
- Airplane mode turns Bluetooth off as before, and with it the headphones.

## Simulator

`--builtin speaker` gives the simulated device the codec (speaker and jack); script `jack in|out`.
The pretend Bluetooth headphones "Sam's Earbuds" and speaker "Desk Speaker" (`sim/aout_fake.c`):
`btaudio near|away`,
`btaudio key play|pause|next|prev`. `aout is NAME [MS]` fails unless the sound goes to NAME
(`module`, `speaker`, `headphones`, `bluetooth`, `none`) and, with MS, at least that much has played
there. Outputs take samples at the real rate of simulated time.

USB-C audio adapters are not supported (user, 2026-12-16; `docs/decisions.md`).

The screen test `tests/ui/audioout.txt` plays through the speaker, the jack, a chosen output and
the earbuds, with their buttons and their going away.

**Untested on hardware**: the codec part, the I2S program and the A2DP code compile and run only
against simulated chips.
