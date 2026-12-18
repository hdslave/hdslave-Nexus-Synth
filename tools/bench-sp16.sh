#!/bin/sh
# The SP-16 edition's cost: guest instructions a 64-frame callback at 44.1 kHz, counted under qemu-arm (Cortex-A9) by
# tools/qemu-callback-count.c around each process call of tests/sp16-bench.cpp, which loads the unit binary itself.
# Runs inside the SP-16 toolchain image; QEMU's plug-in header (qemu-plugin.h of QEMU 7.2, the image's qemu-arm) must
# be in QEMU_PLUGIN_INCLUDE (default build/: it is not part of this repository).
#   tools/bench-sp16.sh [SCENE ...]     (default: every model with 1 and 4 voices, the strikes, worst, pad, typical, silent)
#   BENCH_RATE=48000 tools/bench-sp16.sh ...   the same at another host rate (48 kHz: no resampling)
#   from the Mac: docker --context colima run --rm -v "$PWD:/work" -w /work --ulimit stack=268435456 sp16-toolchain:gcc11-egl sh tools/bench-sp16.sh
set -eu
cd "$(dirname "$0")/.."
make -s build/Nexus-sp16.clap SP16_CXX=arm-linux-gnueabi-g++ >/dev/null
cc -O2 -fPIC -shared -I"${QEMU_PLUGIN_INCLUDE:-build}" tools/qemu-callback-count.c -o build/qemu-callback-count.so
arm-linux-gnueabi-g++ -std=c++17 -O2 -Wall -Wextra -Werror -Wno-psabi -march=armv7-a -no-pie -Ithird_party/clap/include \
    tests/sp16-bench.cpp -static-libgcc -static-libstdc++ -ldl -o build/sp16-bench
markers=$(arm-linux-gnueabi-nm build/sp16-bench | awk '$3=="bench_begin" {b=$1} $3=="bench_end" {e=$1} END {if (!b || !e) exit 1; print "begin=" b ",end=" e}')
if [ "$#" -eq 0 ]; then
    set --
    m=0
    while [ $m -lt 24 ]; do set -- "$@" "model:$m:1" "model:$m:4"; m=$((m + 1)); done
    set -- "$@" strike:2 strike:6 strike:14 strike:16 strike:18 worst pad typical silent
fi
for scene do
    report=$(qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot -plugin "./build/qemu-callback-count.so,$markers" build/sp16-bench build/Nexus-sp16.clap "$scene" "${BENCH_RATE:-44100}" 2>&1) || {
        echo "$report" >&2
        exit 1
    }
    echo "$report" | awk -v s="$scene" '/rms/ {rms=$3} /average/ {avg=$6; max=$8; n=$9} END {gsub(",", "", avg); printf "%-12s average %9s  max %9s  %s callbacks)  rms %s\n", s, avg, max, n, rms}'
done
