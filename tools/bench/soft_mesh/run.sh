#!/bin/sh
# Runs soft-mesh-bench on Goggles 3 connected by USB: run.sh DIR [GAME.mesh...]   (DIR: where build.sh ... goggles put it)
# It only computes. Its folder is in tinkerglass's temp folder, which tinkerglass must have made since the goggles were
# switched on (its `status` does), and is deleted at the end.
set -eu
O=$1; shift
[ -x "$O/soft-mesh-bench" ] || { echo "build it first: tools/bench/soft_mesh/build.sh $O goggles"; exit 2; }
[ "$(adb devices | grep -c 'device$')" = 1 ] || { echo "connect the goggles, and nothing else"; exit 1; }
tmp=/data/tinkerglass/tmp at=$tmp/soft_mesh
ready=$(adb shell "[ -d $tmp ] && [ ! -L $tmp ] && grep -qF \"\$(cat /proc/sys/kernel/random/boot_id)\" $tmp/.boot && echo ready || echo no" | tr -d '\r')
[ "$ready" = ready ] || { echo "tinkerglass has not made its temp folder since power-on: run its status first. Nothing was written"; exit 1; }
[ -z "$(adb shell 'pidof fpvos_view' | tr -d '\r')" ] || { echo "fpvOS runs on the goggles: exit it first. Nothing was written"; exit 1; }
free=$(adb shell "sed -n 's/^MemAvailable: *\([0-9]*\).*/\1/p' /proc/meminfo" | tr -d '\r')
[ "${free:-0}" -ge 90000 ] || { echo "only $((${free:-0} / 1024)) MB of memory are free, 90 are wanted: restart the goggles. Nothing was written"; exit 1; }
made=$(adb shell "umask 022; mkdir $at && echo made || echo no" | tr -d '\r' | tail -1)
[ "$made" = made ] || { echo "$at is there already: another test runs, or one was cut off (a restart empties it)"; exit 1; }
trap 'adb shell "rm -r $at" >/dev/null 2>&1 || echo "could not delete $at: a restart empties it"' EXIT
trap 'exit 130' INT TERM HUP
adb push "$O/soft-mesh-bench" "$@" "$at/" >/dev/null
adb shell "chmod 755 $at/soft-mesh-bench && cd $at && exec nice -n 10 ./soft-mesh-bench draw \$(ls *.mesh 2>/dev/null)" | tee "$O/goggles.txt"
grep -q "a second" "$O/goggles.txt" || { echo "it did not run"; exit 1; }
