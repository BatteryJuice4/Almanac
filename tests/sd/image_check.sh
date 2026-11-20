#!/usr/bin/env bash
# The firmware's FAT code (via pda-sim --sd-image) writes files that dosfstools accepts:
# on an image it formats itself (MBR + FAT16) and on one made by mkfs.fat (FAT32).
# Usage: image_check.sh PDA_SIM WORK_DIR
set -euo pipefail
sim=$1
work=$2
rm -rf "$work" && mkdir -p "$work"
cat > "$work/put.txt" <<'S'
putfile /sd/notes/hello_world.txt Hello from the PDA\n
putfile /sd/café.md x
putfile /sd/a/b/c/A_rather_long_file_name_for_testing.txt deep
putfile /sd/notes/hello_world.txt Saved twice\n
rmfile /sd/café.md
quit
S
run() { "$sim" --headless --script "$work/put.txt" --sd-image "$1" --data-dir "$work/data" --clean-data; }

# 1. A new image: the sim creates and formats it (partitioned, like a real card).
run "$work/new.img"
python3 - "$work/new.img" "$work/part.img" <<'P'
import struct, sys
b = open(sys.argv[1], 'rb').read()
assert b[510:512] == b'\x55\xaa', 'no MBR'
start, count = struct.unpack('<II', b[454:462])
open(sys.argv[2], 'wb').write(b[start * 512:(start + count) * 512])
P
fsck.fat -n "$work/part.img"
fsck.fat -n -l "$work/part.img" | grep -q 'A_rather_long_file_name_for_testing.txt'

# 2. A card formatted on a PC.
mkfs.fat -C -F 32 -n PCCARD "$work/pc.img" 65536 > /dev/null
run "$work/pc.img"
fsck.fat -n "$work/pc.img"
list=$(fsck.fat -n -l "$work/pc.img")
grep -q '/NOTES/hello_world.txt' <<< "$list"
! grep -q 'caf' <<< "$list"
echo ok
