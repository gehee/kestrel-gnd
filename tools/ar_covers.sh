#!/bin/bash
# The covers of the games that come with the goggles, made again: tools/ar_covers.sh <ar_cover> <mods folder>
set -e
C=$1; M=$2; T=$(mktemp -d)
one() {   # mod file quality, then ar_cover's own
    local to=$M/$1/$2 q=$3 n=$1-$2; shift 3
    "$C" "$@" --out "$T/$n.ppm"
    ffmpeg -v error -y -i "$T/$n.ppm" -map_metadata -1 -fflags +bitexact -flags:v +bitexact -pix_fmt yuvj420p -q:v $q "$to"
}
one ar-gates cover.jpg 4 gates --at 22.4 --hfov 90 --sky dusk &
one popup-gates cover.jpg 4 popup --at 14.8 --from 4,-7,-1 --to 30,4,2 --hfov 80 --sky sunset &
one coin-run cover.jpg 4 coins --at 70 --hfov 70 --sky sunset &
wait
one freestyle-playground cover.jpg 4 tower --at 14 --about thing --from 14,28,-4 --to 0,3,1 --hfov 72 --sky storm &
one air-race cover.jpg 4 airrace --at 14.6 --hfov 110 --sky violet &
one bando cover.jpg 5 bando --at 36 --about thing --from -44,30,4 --to 0,0,0 --hfov 65 --sky storm &
one snake cover.jpg 4 snake --at 140 --from -26,-6,6 --to 0,4,-1 --hfov 70 --sky night &
wait
one lockdown cover.jpg 4 lockdown --at 26 --from 0,0,0 --to 10,0,1.5 --hfov 50 --sky night &
one worlds cover.jpg 6 island --look lowpoly --at 40 --about thing --from 70,-40,20 --to 0,8,-2 --hfov 65 --sky dusk &
one worlds cover-world-1.jpg 6 canyon --look lowpoly --at 32.5 --hfov 95 --sky sunset &
wait
rm -r "$T"
