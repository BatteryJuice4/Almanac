#!/bin/sh
# Fuzz testing the readers of outside data (tests/fuzz/fuzz_readers.c) with clang's libFuzzer and
# its address and undefined-behaviour checks. Usage: tools/fuzz.sh [SECONDS] (default 600).
# Builds into ../build-fuzz (beside the repository: about 300 MB); crashes are saved there as
# crash-*: rerun one with ../build-fuzz/fuzz_readers FILE.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
build="$here/../build-fuzz"
secs=${1:-600}
CC=clang cmake -S "$here/sim" -B "$build" -G Ninja -DPDA_FUZZ=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
cmake --build "$build" -j2 --target fuzz_readers
rm -rf "$build/seeds"
python3 "$here/tools/mkfuzzseeds.py" "$build/seeds"
mkdir -p "$build/corpus"
cd "$build"
ASAN_OPTIONS=detect_leaks=0:allocator_may_return_null=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
    ./fuzz_readers -max_total_time="$secs" -max_len=262144 -rss_limit_mb=1536 -timeout=10 \
    -print_final_stats=1 corpus seeds
