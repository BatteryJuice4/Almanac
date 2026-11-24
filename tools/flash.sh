#!/usr/bin/env bash
# Flash build/pda.uf2 to a connected board (Pico Plus 2 W) and open its USB serial console.
#   tools/flash.sh            flash, then attach to /dev/ttyACM0
#   tools/flash.sh --no-term  flash only
# If the board is running our firmware, picotool -f reboots it into BOOTSEL first;
# otherwise hold BOOTSEL while plugging it in.
set -euo pipefail
cd "$(dirname "$0")/.."
PICOTOOL=$(command -v picotool || echo build/_deps/picotool/picotool)
"$PICOTOOL" load -x build/pda.uf2 -f
[[ "${1:-}" == "--no-term" ]] && exit 0
PORT=${PDA_PORT:-/dev/ttyACM0}
echo "waiting for $PORT ..."
for _ in $(seq 50); do [[ -e $PORT ]] && break; sleep 0.1; done
exec python3 -m serial.tools.miniterm "$PORT" 115200 2>/dev/null || exec screen "$PORT" 115200
