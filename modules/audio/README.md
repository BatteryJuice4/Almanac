# Audio module firmware

The audio module's own firmware: a Seeed XIAO ESP32S3 records from an ICS-43434 I2S
microphone and plays through a MAX98357A amplifier, talking to the PDA over the expansion
UART. Design, link, files and pins: [`docs/audio.md`](../../docs/audio.md).

| Folder | What |
|---|---|
| `src/` | What the module does (`audmod.c`): answers the PDA, records numbered ADPCM blocks, plays the PDA's blocks paced by the clock. Pure C, no hardware. The simulator (`sim/audio_fake.c`, also the camera module's microphone) and `tests/unit/test_audio.c` run this same code |
| `esp32s3/` | The chip: pins, UART, the two I2S controllers, power to the microphone and amplifier (`main/main.c`); an ESP-IDF 5 project |

The frames, the ADPCM coder and the link's payloads are the PDA's own
(`firmware/os/cam_proto.c`, `adpcm.c`, `aud_proto.c`), so both ends always agree.

## Building

**Not yet compiled** (2026-12-06): ESP-IDF needs about 2 GB of disk and the development
PC had 0.7 GB free. With ESP-IDF 5.x installed:

```bash
cd modules/audio/esp32s3
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/ttyACM0 flash monitor     # the XIAO's own USB port
```

Then write the module's ID EEPROM (a 24AA02 on the module board):

```bash
tools/mkmodid.py --vendor 1 --product 6 --ma 250 --baud 921600 \
    --flags uart,open,apppower --app voice --name "Audio Module" -o audio-id.bin
```

The logic is tested on the PC (`ctest -R audio`). On the chip, follow the bring-up
checklist in `docs/audio.md`. **Untested on hardware.**
