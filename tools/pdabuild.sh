#!/bin/sh
# pdabuild.sh — builds a native Almanac app package (sdk/include/pda_native.h).
#
#   tools/pdabuild.sh [--sim] [--device] [--for LIST] [--out DIR] [--check TEST] PACKAGE.pda
#
#   --sim       app.so for the simulator (the default when neither is given: both)
#   --device    for the device: app.bin, unless --for says otherwise
#   --for LIST  the processors to build for, with commas: arm (app.bin, needs
#               arm-none-eabi-gcc), riscv32 (app.riscv32.bin, needs a RISC-V GCC,
#               sdk/native/riscv32.cmake; for Rust its target, which cargo-pda names), or all
#   --out DIR   build folders and the results go in DIR (default: build folders in
#               PACKAGE/build, results in PACKAGE itself)
#   --check T   afterwards, run T (test_native_bin) on each device file made
#
# A package with a CMakeLists.txt is a C/C++ app (sdk/native/pda_app.cmake); one with a
# Cargo.toml is a Rust app (the Almanac Rust SDK's cargo-pda; see sdk/docs).
set -e
sim=0; device=0; out=""; check=""; machines="arm"
while [ $# -gt 1 ]; do
    case "$1" in
        --sim) sim=1 ;;
        --device) device=1 ;;
        --for) device=1; machines=$(echo "$2" | tr , " "); shift ;;
        --out) out="$2"; shift ;;
        --check) check="$2"; shift ;;
        *) echo "pdabuild: unknown option $1" >&2; exit 2 ;;
    esac
    shift
done
pkg="$1"
[ -n "$pkg" ] && [ -d "$pkg" ] || { echo "usage: pdabuild.sh [--sim] [--device] [--for arm,riscv32|all] [--out DIR] PACKAGE.pda" >&2; exit 2; }
[ $sim = 0 ] && [ $device = 0 ] && sim=1 && device=1
[ "$machines" = all ] && machines="arm riscv32"
made=""
for m in $machines; do
    case "$m" in
        arm) made="$made app.bin" ;;
        riscv32) made="$made app.riscv32.bin" ;;
        *) echo "pdabuild: unknown processor $m (arm, riscv32 or all)" >&2; exit 2 ;;
    esac
done
here=$(cd "$(dirname "$0")/.." && pwd)
pkg=$(cd "$pkg" && pwd)
if [ -n "$out" ]; then mkdir -p "$out"; out=$(cd "$out" && pwd); builds="$out"; results="$out"
else builds="$pkg/build"; results="$pkg"; fi
gen=""
command -v ninja >/dev/null 2>&1 && gen="-G Ninja"

if [ -f "$pkg/CMakeLists.txt" ]; then
    if [ $sim = 1 ]; then
        cmake -S "$pkg" -B "$builds/sim" $gen -DPDA_SDK="$here/sdk" -DPDA_PACKAGE_DIR="$results" >/dev/null
        cmake --build "$builds/sim"
    fi
    if [ $device = 1 ]; then
        for m in $machines; do
            case "$m" in
                arm) dir="$builds/device"; chain=arm-none-eabi ;;
                *) dir="$builds/device-$m"; chain=$m ;;
            esac
            cmake -S "$pkg" -B "$dir" $gen -DPDA_SDK="$here/sdk" -DPDA_PACKAGE_DIR="$results" \
                -DCMAKE_TOOLCHAIN_FILE="$here/sdk/native/$chain.cmake" >/dev/null
            cmake --build "$dir"
        done
    fi
elif [ -f "$pkg/Cargo.toml" ]; then
    command -v cargo-pda >/dev/null 2>&1 || { echo "pdabuild: Rust apps need cargo-pda (the Almanac Rust SDK)" >&2; exit 1; }
    [ $sim = 1 ] && cargo pda build --sim --manifest-path "$pkg/Cargo.toml" --out "$results"
    if [ $device = 1 ]; then
        list=$(echo $machines | tr " " ,)
        # (an older cargo-pda builds for Arm only, and has no --for)
        if [ "$list" = arm ]; then list=""; else list="--for $list"; fi
        cargo pda build --device $list --manifest-path "$pkg/Cargo.toml" --out "$results"
    fi
else
    echo "pdabuild: $pkg has neither CMakeLists.txt (C) nor Cargo.toml (Rust)" >&2
    exit 1
fi
if [ -n "$check" ] && [ $device = 1 ]; then
    for f in $made; do "$check" "$results/$f"; done
fi
