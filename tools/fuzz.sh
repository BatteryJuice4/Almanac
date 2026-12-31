#!/bin/sh
# Fuzz testing with clang's libFuzzer and its address and undefined-behaviour checks.
# Usage: tools/fuzz.sh [SECONDS] [readers|ja] (default 600 seconds, readers). docs/fuzzing.md
#   readers  the readers of outside data (tests/fuzz/fuzz_readers.c)
#   ja       Japanese read aloud (tests/fuzz/fuzz_ja.c): damaged dictionaries always; with PDA_JA_DIC
#            naming a ja-JP_dic.bin (tools/getvoices.py DIR ja-JP), text through the dictionary and
#            the voice, and damaged voice files
# Builds into ../build-fuzz (beside the repository: about 300 MB); crashes are saved there as
# crash-*: rerun one with ../build-fuzz/fuzz_<target> FILE.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
build="${FUZZ_BUILD:-$here/../build-fuzz}" # (FUZZ_BUILD=DIR: elsewhere)
secs=${1:-600}
target=fuzz_${2:-readers}
CC=clang cmake -S "$here/sim" -B "$build" -G Ninja -DPDA_FUZZ=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
cmake --build "$build" -j2 --target "$target"
rm -rf "$build/seeds-$target"
if [ "$target" = fuzz_ja ]; then
    python3 "$here/tools/mkfuzzseeds_ja.py" "$build/seeds-$target"
    len=1100000 # a whole voice file
else
    python3 "$here/tools/mkfuzzseeds.py" "$build/seeds-$target"
    len=262144
fi
mkdir -p "$build/corpus-$target"
cd "$build"
ASAN_OPTIONS=detect_leaks=0:allocator_may_return_null=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
    "./$target" -max_total_time="$secs" -max_len=$len -rss_limit_mb=1536 -timeout=10 \
    -print_final_stats=1 "corpus-$target" "seeds-$target"
