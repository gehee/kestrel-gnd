#!/bin/sh
# SPDX-License-Identifier: MIT
# fpvOS ModKit: builds a program mod's src/*.c into the one file the goggles run.
#
#   modkit/sdk/build.sh <mod folder> rk3568     ->  <mod>/bin/rk3568/main    (goes into the mod's zip)
#   modkit/sdk/build.sh <mod folder> pc         ->  <mod>/build/pc/main      (for modkit-check --program; never in the zip)
#
# The program is one static file: the box it runs in on the goggles has no disk to load a
# library from. The same source and the same compiler give the same file, byte for byte.
#
# Compilers: CC for pc (default cc); CC_RK3568 for the Caddx Ascent VRX Pro's chip (default
# aarch64-linux-gnu-gcc, or cc on a 64-bit ARM Linux computer).
set -eu
if [ $# -ne 2 ]; then echo "usage: build.sh <mod folder> <rk3568|pc>" >&2; exit 2; fi
mod=${1%/}
chip=$2
sdk=$(cd "$(dirname "$0")" && pwd)
[ -f "$mod/mod.json" ] || { echo "build.sh: no mod.json in $mod" >&2; exit 2; }
srcs=$(find "$mod/src" -name '*.c' 2>/dev/null | LC_ALL=C sort)
[ -n "$srcs" ] || { echo "build.sh: no .c file in $mod/src" >&2; exit 2; }
flags="-std=c99 -O2 -Wall -Wextra -fno-ident -ffile-prefix-map=$mod=."
case $chip in
pc)
    out=$mod/build/pc/main
    cc=${CC:-cc}
    [ "$(uname -s)" = Linux ] && flags="$flags -static -Wl,--build-id=none"
    ;;
rk3568)
    out=$mod/bin/rk3568/main
    if [ -n "${CC_RK3568:-}" ]; then cc=$CC_RK3568
    elif command -v aarch64-linux-gnu-gcc >/dev/null 2>&1; then cc=aarch64-linux-gnu-gcc
    elif [ "$(uname -s)-$(uname -m)" = Linux-aarch64 ]; then cc=cc
    else echo "build.sh: no compiler for rk3568: install aarch64-linux-gnu-gcc, or set CC_RK3568" >&2; exit 2
    fi
    flags="$flags -static -mcpu=cortex-a55 -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,--build-id=none -s"
    ;;
*)
    echo "build.sh: \"$chip\" is no chip we build for: rk3568, or pc" >&2
    exit 2
    ;;
esac
mkdir -p "$(dirname "$out")"
# shellcheck disable=SC2086
SOURCE_DATE_EPOCH=0 $cc $flags -I"$sdk" -o "$out" $srcs -lm
echo "$out  $(wc -c < "$out" | tr -d ' ') bytes"
