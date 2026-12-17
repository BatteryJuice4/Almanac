#!/usr/bin/env bash
# Flash build/pda.uf2 to a connected board (Pico Plus 2 W) and open its USB serial console.
#   tools/flash.sh            flash, then attach to /dev/ttyACM0
#   tools/flash.sh --no-term  flash only
#   tools/flash.sh --first    write the partition table first (once per board, or after
#                             `picotool erase`): two firmware slots for updates over Wi-Fi
#                             (firmware/port/rp2350/partitions.json, docs/firmware-update.md)
# If the board is running our firmware, picotool -f reboots it into BOOTSEL first;
# otherwise hold BOOTSEL while plugging it in.
set -euo pipefail
cd "$(dirname "$0")/.."
PICOTOOL=$(command -v picotool || echo build/_deps/picotool/picotool)
if [[ "${1:-}" == "--first" ]]; then
    shift
    "$PICOTOOL" partition create firmware/port/rp2350/partitions.json build/pt.uf2
    "$PICOTOOL" load build/pt.uf2 -f
fi
# With the partition table, the image goes into the slot not running, and its first start is a
# trial (UNTESTED ON HARDWARE: if the board stays in BOOTSEL after this, copy build/pda.uf2 onto
# its RP2350 drive instead: the boot ROM starts a dropped UF2 as an update).
"$PICOTOOL" load -x build/pda.uf2 -f
[[ "${1:-}" == "--no-term" ]] && exit 0
PORT=${PDA_PORT:-/dev/ttyACM0}
echo "waiting for $PORT ..."
for _ in $(seq 50); do [[ -e $PORT ]] && break; sleep 0.1; done
exec python3 -m serial.tools.miniterm "$PORT" 115200 2>/dev/null || exec screen "$PORT" 115200
