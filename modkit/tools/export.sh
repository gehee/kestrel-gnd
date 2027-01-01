#!/usr/bin/env bash
# fpvOS ModKit: makes the tree of the ModKit repository from the goggles program's tree.
#
#   export.sh <new folder>
#
# The ModKit repository, https://github.com/gehee/fpvOS_modkit, is what a mod's release workflow
# checks out: the kit (modkit/), the AR games' own code the checker is built from, and the release
# workflow where GitHub runs it. It is a copy: the work is done in the goggles program's tree, and
# this script is run again for each release of the kit. It copies, and does nothing else: no
# commit, no push.
#
#   <new folder>/
#     .github/workflows/mod-release.yml    from modkit/workflows/
#     modkit/                              the kit: pages, template, examples, tools
#     ar/ armod/ motion/ mods2/ synth/ ...  what modkit/CMakeLists.txt builds the checker from
#     LICENSE  README.md
#
# The catalog is in the fpvOS Companion's repository for now, so its workflow stays in modkit/workflows/.
#
# Not in it: what is there for mods with a program of their own (modkit/sdk, templates/ar-game-native). They come later.
#
# Only files git knows or would take are copied (nothing ignored, nothing built).
set -euo pipefail
if [ $# -ne 1 ]; then
    echo "usage: export.sh <new folder>" >&2
    exit 2
fi
out=$1
here=$(cd "$(dirname "$0")/../.." && pwd)
if [ -e "$out" ] && [ -n "$(ls -A "$out" 2>/dev/null)" ]; then
    echo "export.sh: $out is not empty: give a new folder" >&2
    exit 1
fi
mkdir -p "$out"
out=$(cd "$out" && pwd)
cd "$here"

# What the checker is built from (modkit/CMakeLists.txt), and the kit itself.
paths=(
    modkit
    ar armod modhost mods2 synth
    base/bus.hpp base/scene3d.hpp base/sound_cmd.hpp
    motion/quat.hpp motion/trick_moves.hpp motion/trick_moves.cpp motion/tricks.hpp motion/tricks.cpp
    third_party/luau third_party/nlohmann third_party/stb
    cmake/embed_mods.cmake
    tools/modkit_check.cpp tools/test/ar_pilot.hpp
    LICENSE
)
git ls-files -co --exclude-standard -z -- "${paths[@]}" | while IFS= read -r -d '' f; do
    [ -f "$f" ] || continue                 # (deleted in the work tree)
    case "$f" in modkit/sdk/*|modkit/templates/ar-game-native/*) continue ;; esac
    mkdir -p "$out/$(dirname "$f")"
    cp -p "$f" "$out/$f"
done
mkdir -p "$out/.github/workflows"
cp -p modkit/workflows/mod-release.yml "$out/.github/workflows/"

cat > "$out/README.md" <<'EOF'
# fpvOS ModKit

What a mod for fpvOS goggles is made with, checked with and released with.

- **Your first mod, step by step:** [`modkit/FIRST-MOD.md`](modkit/FIRST-MOD.md)
- **How it works, in pictures:** [`modkit/GUIDE.md`](modkit/GUIDE.md)
- **Everything a game can use, on one page:** [`modkit/templates/ar-game/AGENTS.md`](modkit/templates/ar-game/AGENTS.md)
- **All of the kit:** [`modkit/README.md`](modkit/README.md)
- **What checks it, and why:** [`modkit/ARCHITECTURE.md`](modkit/ARCHITECTURE.md)
- **Be listed in the fpvOS Companion:** [`modkit/catalog/README.md`](modkit/catalog/README.md)

This repository is a copy, made from the goggles program's own tree (kestrel-gnd) for each release of
the kit: what is changed here is lost at the next one. `ar/`, `armod/`, `modhost/`, `motion/`, `mods2/` and `synth/`
are the AR games' code as the goggles have it, so that the checker here flies a mod with the same rules.

**Licence:** what goes into a mod (`modkit/templates/`, `modkit/examples/`) is MIT, each with its
own `LICENSE`. All the rest is GPLv3 ([`LICENSE`](LICENSE)), and `third_party/` has its own licences.
EOF

n=$(cd "$out" && find . -type f | wc -l | tr -d ' ')
echo "export.sh: $n files in $out"
