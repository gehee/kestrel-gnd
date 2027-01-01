#!/bin/sh
# The UI simulator: both HUD engines draw the same scenes (ui/sim_scenes.hpp)
# with no goggle - the VRX Pro's GLES HUD (tools/test/hud_shot.cpp) on Mesa's
# software rasteriser, the AR9311s' LVGL one (ui_lvgl/ui_shot.cpp) - at 1080p
# and 720p, and a sheet lays them side by side (tools/ui_sim_sheet.cpp),
# flagging the scenes that differ and the VRX Pro's alpha-0 glow pixels.
#
#   tools/ui_sim.sh            build in Docker, render, write the sheet, open it
#   tools/ui_sim.sh --no-open  the same, not opened
#   tools/ui_sim.sh --check    the test: not opened, exit 1 on any difference
#                              tools/ui_sim_exceptions.txt does not excuse
#
# UI_SIM_ONLY=link_ tools/ui_sim.sh ...   only the scenes whose names start so
#
# Writes .local/ui-sim/<time>/index.html (.local/ui-sim/latest points at the
# newest), keeping the last UI_SIM_KEEP runs (3); builds in .local/ui-sim/b-pc
# and b-lv, kept between runs.
#
# Limits: llvmpipe's fonts and blending are close to the VRX Pro's Mali, not
# pixel-identical; and the VRX Pro pictures are what its screen recording
# shows, not its live panel (which drops alpha-0 pixels over the video - the
# sheet flags those pixels instead).
#
# Needs Docker (on a Mac: Colima) and an image with the PC build's packages
# (gbm, EGL/GLES with Mesa, cairo, drm, cmake, ninja): kg-lead-pc by default.
# With libopus-dev too the VRX Pro's DVR menu has its Audio Record row, as the
# receiver's own build has; without it row_dvr_07 differs.
# Inputs, each overridable:
#   UI_SIM_IMAGE    kg-lead-pc:latest
#   UI_SIM_ARLIBRE  ~/Sandbox/ar_libre (lib/arlink.c: the radio client the PC build links)
#   UI_SIM_LVGL     an LVGL 9.2.2 source tree
#                   (~/Sandbox/kestrel-gnd-parity/.local/b-ascent/_deps/lvgl-src)
#   UI_SIM_UI_SRC   a folder with ChakraPetch-SemiBold.ttf, OFL.txt and background.png
#                   (~/Sandbox/fpvOS/output/kestrel-runtime/work-ascent)
set -e

if [ "$1" = "--in-container" ]; then
    # ---- inside the container: /src the repo, OUT the run's folder ----------
    OUT=$2
    CHECK=$3
    J=$(nproc)
    echo "== VRX Pro HUD (PC build, hud_shot)"
    B=/src/.local/ui-sim/b-pc; mkdir -p $B
    if [ ! -f $B/libar8030_client.a ]; then
        cc -c /arlibre/lib/arlink.c -I/arlibre/include -I/arlibre/lib -o $B/arlink.o
        ar rcs $B/libar8030_client.a $B/arlink.o
    fi
    cmake -S /src -B $B -G Ninja -DKESTREL_TESTS=ON -DAR8030_LIB=$B/libar8030_client.a \
        -DKESTREL_GND_GIT_HASH_FALLBACK=test >$B/cmake.log 2>&1 || { tail -30 $B/cmake.log; exit 1; }
    ninja -C $B -j$J hud_shot >$B/ninja.log 2>&1 || { grep -E "error|FAILED" -A3 $B/ninja.log | head -40; exit 1; }
    echo "== AR9311 HUD (LVGL tools, kestrel-ui-sim, its assets)"
    L=/src/.local/ui-sim/b-lv; mkdir -p $L
    cmake -S /src -B $L -G Ninja -DKESTREL_LVGL_TOOLS_ONLY=ON -DKESTREL_LVGL_SOURCE_DIR=/lvgl \
        -DKESTREL_UI_FONT=/ui-src/ChakraPetch-SemiBold.ttf -DKESTREL_UI_BACKGROUND=/ui-src/background.png \
        >$L/cmake.log 2>&1 || { tail -30 $L/cmake.log; exit 1; }
    ninja -C $L -j$J kestrel-ui-sim kestrel-ui-profiles kg_ui >$L/ninja.log 2>&1 || { grep -E "error|FAILED" -A3 $L/ninja.log | head -40; exit 1; }
    echo "== the sheet's tool"
    c++ -std=c++17 -O2 -I/src /src/tools/ui_sim_sheet.cpp $L/libkg_ui.a \
        $(pkg-config --cflags --libs cairo) -lpthread -o /src/.local/ui-sim/ui_sim_sheet
    echo "== rendering"
    for r in 1080 720; do mkdir -p $OUT/vrxpro/$r $OUT/ar9311/$r $OUT/png; done
    # (HUD_SHOT_ASSETS: the idle screen's background.png, as the AR9311's assets bake it.)
    # The VRX Pro's two sizes at once (llvmpipe is the slow part); the AR9311's after.
    HUD_SHOT_ASSETS=/ui-src HUD_SHOT_HEIGHT=1080 $B/hud_shot $OUT/vrxpro/1080 scenes >$OUT/vrxpro/1080/log.txt 2>&1 &
    P1=$!
    HUD_SHOT_ASSETS=/ui-src HUD_SHOT_HEIGHT=720 $B/hud_shot $OUT/vrxpro/720 scenes >$OUT/vrxpro/720/log.txt 2>&1 &
    P2=$!
    $L/ui_lvgl/kestrel-ui-sim $L/ui-assets/1920x1080 $OUT/ar9311/1080 1080 10 >$OUT/ar9311/1080/log.txt 2>&1 || echo "kestrel-ui-sim 1080 failed (see its log.txt)"
    $L/ui_lvgl/kestrel-ui-sim $L/ui-assets/1280x720 $OUT/ar9311/720 720 10 >$OUT/ar9311/720/log.txt 2>&1 || echo "kestrel-ui-sim 720 failed (see its log.txt)"
    wait $P1 || echo "hud_shot 1080 failed (see its log.txt)"
    wait $P2 || echo "hud_shot 720 failed (see its log.txt)"
    echo "== the sheet"
    /src/.local/ui-sim/ui_sim_sheet $OUT /src/tools/ui_sim_exceptions.txt $CHECK
    exit $?
fi

# ---- on the host -------------------------------------------------------------
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OPEN=1
CHECK=
[ "$1" = "--no-open" ] && OPEN=0
[ "$1" = "--check" ] && { OPEN=0; CHECK=--check; }
: "${DOCKER_CONFIG:=$HOME/Sandbox/fpvos-docker/.docker}"
[ -z "$DOCKER_HOST" ] && [ -S "$HOME/.colima/default/docker.sock" ] && DOCKER_HOST=unix://$HOME/.colima/default/docker.sock
export DOCKER_CONFIG DOCKER_HOST
IMAGE=${UI_SIM_IMAGE:-kg-lead-pc:latest}
ARLIBRE=${UI_SIM_ARLIBRE:-$HOME/Sandbox/ar_libre}
LVGL=${UI_SIM_LVGL:-$HOME/Sandbox/kestrel-gnd-parity/.local/b-ascent/_deps/lvgl-src}
UISRC=${UI_SIM_UI_SRC:-$HOME/Sandbox/fpvOS/output/kestrel-runtime/work-ascent}
for f in "$ARLIBRE/lib/arlink.c" "$LVGL/CMakeLists.txt" "$UISRC/ChakraPetch-SemiBold.ttf" "$UISRC/OFL.txt" "$UISRC/background.png"; do
    [ -f "$f" ] || { echo "missing: $f (see the inputs at the top of $0)" >&2; exit 1; }
done
# A fresh folder each run (inside the repo: Docker on a Mac sees only $HOME).
STAMP=$(date +%Y%m%d-%H%M%S)
REL=.local/ui-sim/$STAMP
mkdir -p "$ROOT/$REL"
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp ${UI_SIM_ONLY:+-e "UI_SIM_ONLY=$UI_SIM_ONLY"} \
    -v "$ROOT:/src" -v "$ARLIBRE:/arlibre:ro" -v "$LVGL:/lvgl:ro" \
    -v "$UISRC/ChakraPetch-SemiBold.ttf:/ui-src/ChakraPetch-SemiBold.ttf:ro" \
    -v "$UISRC/OFL.txt:/ui-src/OFL.txt:ro" -v "$UISRC/background.png:/ui-src/background.png:ro" \
    -v "$UISRC/ChakraPetch-SemiBold.ttf:/usr/local/share/fonts/ChakraPetch-SemiBold.ttf:ro" \
    "$IMAGE" sh /src/tools/ui_sim.sh --in-container "/src/$REL" $CHECK || RC=$?
ln -sfn "$STAMP" "$ROOT/.local/ui-sim/latest"
# Only the last few runs kept (about 3 GB each): UI_SIM_KEEP of them, 3 by
# default; the builds (b-pc, b-lv) and this run are never removed.
KEEP=${UI_SIM_KEEP:-3}
case "$KEEP" in ''|*[!0-9]*) KEEP=3 ;; esac
[ "$KEEP" -lt 1 ] && KEEP=1
RUNS="$ROOT/.local/ui-sim"
ls -1d "$RUNS"/[0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]-[0-9][0-9][0-9][0-9][0-9][0-9] 2>/dev/null |
    sort -r | tail -n +$((KEEP + 1)) | while read -r old; do
        case "$old" in "$RUNS"/2*-*) [ "$(basename "$old")" = "$STAMP" ] || rm -rf "$old" ;; esac
    done
echo "sheet: $ROOT/$REL/index.html"
if [ $OPEN = 1 ]; then
    if command -v open >/dev/null 2>&1; then open "$ROOT/$REL/index.html"
    elif command -v xdg-open >/dev/null 2>&1; then xdg-open "$ROOT/$REL/index.html"; fi
fi
exit ${RC:-0}
