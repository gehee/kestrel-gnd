#!/bin/sh
# Builds soft-mesh-bench: build.sh OUT_DIR [goggles]
#   for this machine (64-bit ARM Linux), or for the DJI Goggles 3 with the Android NDK in ANDROID_NDK_HOME
set -eu
K=$(cd "$(dirname "$0")/../../.." && pwd)
O=$1; mkdir -p "$O"
if [ "${2:-}" = goggles ]; then
    B=$(ls -d "${ANDROID_NDK_HOME:?an Android NDK, r25 or newer}"/toolchains/llvm/prebuilt/*/bin | head -1)
    CXX=$B/aarch64-linux-android28-clang++ FLAGS="-mcpu=cortex-a55" LINK="-static-libstdc++ -Wl,--gc-sections -s"
else
    CXX=${CXX:-c++} FLAGS=${FLAGS:-} LINK=-lpthread
fi
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
pids=
for f in ar/scene ar/race ar/draw ar/lowpoly ar/wave ar/course ar/stage render/soft_mesh tools/bench/soft_mesh/main; do
    $CXX -std=c++17 -O3 $FLAGS -Wall -Wextra -ffunction-sections -fdata-sections -I"$K" -I"$K/tools/bench/soft_mesh" -c "$K/$f.cpp" -o "$T/$(echo $f | tr / _).o" & pids="$pids $!"
done
for p in $pids; do wait "$p"; done
$CXX "$T"/*.o $LINK -o "$O/soft-mesh-bench"
echo "$O/soft-mesh-bench"
