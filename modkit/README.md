# fpvOS ModKit

A **mod** changes one part of fpvOS without building it: a folder with a `mod.json`, written by
anyone, put on the goggles and taken off again by the pilot. fpvOS ModKit is what a mod's author
needs: the format, a guide, a template, examples, and a checker.

| Kind (`"kind"` in `mod.json`) | What it is | State |
|---|---|---|
| `ar-game` | A game drawn over the live FPV picture: a script in a closed box, with its own 3D models | Here. All it can use: [`templates/ar-game/AGENTS.md`](templates/ar-game/AGENTS.md) |
| `theme` | How the HUD looks. Data only: it runs no code | Later: the goggles list one and say so |
| Sound packs | | Later |

| | |
|---|---|
| [`FIRST-MOD.md`](FIRST-MOD.md) | **Start here**: your first game, from nothing to flying it, in half an hour |
| [`GUIDE.md`](GUIDE.md) | **How it works, in pictures**: from an idea to other pilots, and what there is to do for those who keep ModKit |
| [`templates/ar-game/`](templates/ar-game/) | A game to start from: copy it, rename it, change it |
| [`templates/ar-game/AGENTS.md`](templates/ar-game/AGENTS.md) | **Every call an AR game has, on one page**, for a person and for an assistant (Claude and the like). It is also the template's `CLAUDE.md` |
| [`MODELS.md`](MODELS.md) | **Your own models**: `.glb` files, openings, animations, crowds, shapes made in flight, shaders |
| [`MOD.md`](MOD.md) | **What every mod has**: `mod.json`, its picture, its sounds, limits, a mod as a repository |
| [`ARCHITECTURE.md`](ARCHITECTURE.md) | **How it all fits**: where mods are kept, how one is released and put on, what checks it |
| [`catalog/`](catalog/), [`tools/`](tools/), [`workflows/`](workflows/) | Being listed in the Companion, and how a mod is released |

| Example | |
|---|---|
| [`ring-rush`](examples/ring-rush/) | The game of [`FIRST-MOD.md`](FIRST-MOD.md): 30 seconds, as many rings as you can |
| [`ten-rings`](examples/ten-rings/) | Ten rings against the clock, with an option of each kind and sounds of its own |
| [`balloons`](examples/balloons/) | Ten hot-air balloons that drift: a model with a picture on it |
| [`dragon`](examples/dragon/) | All that a model can do: an animation, a shader, a crowd of embers, a trail made in flight |

## Start

[`FIRST-MOD.md`](FIRST-MOD.md) goes through all of it, step by step. In short:

```
cp -r modkit/templates/ar-game ~/my-mod   # then: "id" and "name" in mod.json, the rules in main.luau
```

With an assistant: open the folder and ask for the game you want. `AGENTS.md` tells it the rest,
and `modkit-check` lets it see what its mod does.

## The checker

It reads a mod as the goggles do and says what is wrong with it. Then it flies it with a made-up quad and writes
down what happened. To build it takes CMake and a C++17 compiler, nothing else (Linux, macOS; on Windows, WSL).

```
cmake -S modkit -B build/modkit
cmake --build build/modkit -j4
build/modkit/modkit-check modkit/examples/ten-rings --pictures shots
```

```
modkit-check <mod folder or zip> [--fly seconds] [--field open|area|room] [--seed n]
             [--pilot targets|hover|wander|away] [--set id=value]... [--map file.json] [--pictures dir]
             [--every seconds] [--sounds dir] [--saved file] [--device id] [--quiet]
```

It ends with 0 when the mod is right and was not stopped, 1 when not, 2 when asked wrongly, 3 when the mod is of a kind
it has no part for yet. Shaders are built on the goggles only.

## What an AR game is

- `mod.json`: its name, version, author, and the receivers it runs on (`devices`).
- `main.luau`: its rules. It puts things into the world and is told what happened to them: flown through, flown into.
- `assets/`: its own models. The goggles have none to lend, so each game looks like its own.
- It runs in a box: no files, no network, no setting of the goggles. A mod that goes wrong is stopped and the plain
  picture stays. The HUD and its warnings are always on top, and holding the button takes the mod away.
- Where things are in the air is the author's to decide. We look at that when we approve a version for the catalog.
- Up to 32 MB. It is kept on the goggles' SD card and read from there.
- C programs, for rules a script is too slow for, come later.

## Put a mod on the goggles

- **fpvOS Companion** > Mods: pick it from the catalog, where every version is one we approved. Or give the
  address of a repository on GitHub, or a zip: the Companion shows what it found, and says that we have not looked at it.
- Or copy the folder (or its zip) to `fpvos/mods` on the goggles' SD card.

More mods: <https://github.com/topics/fpvos-mod>, every repository on GitHub with the topic `fpvos-mod`. Anybody can use that topic: we have
not looked at a mod because it has it. The ones we approved are in the Companion's catalog.

Either way it is kept in `fpvos/mods` on the card, so updating fpvOS keeps it. On the goggles it is a card in the AR panel
like any other. Its page there (OK on the game that is on) has its options, says THIRD-PARTY and who made it, and has
REMOVE THIS MOD.

Today AR runs on the Caddx Ascent VRX Pro. A mod lists where it may run in `devices`; the goggles
refuse one that is not for them.

## Licence

What goes into a mod is MIT: [`templates/`](templates/) and [`examples/`](examples/), each with
its `LICENSE`. Your own code is yours, under the licence you choose: keep the notice of what you started from, and
write your licence in `mod.json`. The rest of the kit (the checker and the tools) is GPLv3 like the goggles' program.
