# Writing an AR game for fpvOS as a program (fpvOS ModKit)

This folder is a mod of the kind **AR game** whose rules are **a program of its own**
(`"engine": "program"`): C code, built for the goggles' chip, run by the goggles in a box.

Most games should be a script instead (`templates/ar-game`): nothing to build, and it runs the
same. Write a program when the rules are heavy work a script cannot do in its 3000 steps a
picture, or when the code exists already in C.

## What is the same as a script mod

**Nearly everything a game can do.** The goggles run the same code behind both: the same things
(`ring`, `coins` ...), the same events (`start`, `pass`, `show` ...), the same
facts (`drone.speed`, `field.floor` ...), the same safety rules, the same `mod.json`.

**Read `../ar-game/AGENTS.md` for the API.** This page only says how each part is written in C.

Not in C yet: reading or setting a thing's **words** (`state`, `lit`, the `color` of a ring that is up, a gun's
`fire` and `aim`), and the true or false a thing's own call gives back. After `fm_do(line, "lay", "")` read
`fm_get_num(line, "count")` to see whether it worked.

## The files

| File | What it is |
|---|---|
| `mod.json` | As a script mod's, with `"engine": "program"` and `"api": "1.1"` |
| `src/*.c` | The rules. One of them has `#define FPVOS_MOD_IMPLEMENTATION` before `#include "fpvos_mod.h"` |
| `.github/workflows/release.yml` | Builds, checks and releases the mod when you push a tag |
| `bin/<chip>/main` | The built program. **Made by the release, never by hand, never committed** |

`fpvos_mod.h` is the kit's one header (`modkit/sdk/fpvos_mod.h`). It is all there is to link.

## From script to C

| In a script | In C |
|---|---|
| `function mode.start() ... end` | `static void start(void) { ... }` and `fm_on("start", start);` in `main` |
| `return mode` | `return fm_run();` at the end of `main` |
| code at the top of `main.luau` | `fm_on("load", load);` |
| `mode.pass(thing, i)` | in `pass`: `fm_arg_thing(0)`, `fm_arg_num(1)` |
| `mode.update(dt)` | in `update`: `fm_arg_num(0)` |
| `mode.trick(t)` | in `trick`: `fm_arg_key_text(0, "kind")`, `fm_arg_key_num(0, "turns")` |
| `local r = world.add("ring", { place = { ahead = { 40, 80 } }, radius = 3 })` | `fm_thing r = fm_add("ring", "place={ahead={40,80}}, radius=%g", 3.0);` |
| `r:remove()` | `fm_remove(r);` |
| `r.dist`, `r.up`, `r.pos` | `fm_get_num(r, "dist")`, `fm_get_flag(r, "up")`, `fm_get_vec(r, "pos")` |
| `gun.health = 50` | `fm_set_num(gun, "health", 50);` |
| `line:lay()` | `fm_do(line, "lay", "");` |
| `hud.title("SCORE " .. n)` | `fm_title("SCORE %d", n);` |
| `hud.sub("RUN OVER", "important")` | `fm_call("hud.sub", "\"RUN OVER\", \"important\"");` |
| `hud.bar(r)` | `fm_call("hud.bar", "@%d", r);` |
| `hud.flash("+1", "good")` | `fm_flash(1, "+1");` |
| `sound.play("pass")` | `fm_sound("pass");` |
| `rng.int(1, 6)` | `fm_rng_int(1, 6)` |
| `best.submit(n)` | `fm_best_submit(n)` |
| `drone.speed`, `field.indoor`, `drone.pos` | `fm_num("drone.speed")`, `fm_flag("field.indoor")`, `fm_vec3("drone.pos")` |
| `settings.level` | `fm_num("settings.level")` (a switch: `fm_flag`) |
| `best.value` | `fm_has("best.value") ? fm_num("best.value") : ...` |
| `print("x", n)` | `fm_print("x %d", n);` |
| any other call `a.b(...)` | `fm_call("a.b", "...")`, or `fm_ask_num("a.b", "...")` for its answer |

Values in the text of `fm_add`, `fm_call` and `fm_do` are written as in a script: numbers, `true`,
`false`, `nil`, `"text"`, `{ name=value, ... }`. A thing is `@` and its number (`"@%d"`); a place
is `<x,y,z>` (`"<%g,%g,%g>"`).

A call that is wrong (a kind that does not exist, an option spelled wrong) stops the mod with the
same words a script would get. Check with `modkit-check`.

## What the box means for the code

- No file, no network, no thread, no second process, no time of day. `fopen`, `socket`, `fork`,
  `time` all fail. Do not use `stdin`/`stdout`: they are the line to the goggles. `fm_print` is
  the way to say something (the checker shows it).
- Memory: 64 MB, the program included. `malloc` works.
- Chance: `fm_rng_*`, never `rand()`: the same flight then plays the same way in the checker.
- **Answer each event quickly.** The goggles wait 4 thousandths of a second a picture. A late
  answer is used a picture later; a program that has not answered for half a second is stopped
  (`MOD STOPPED`, the plain picture stays). Spread long work over pictures, in `update`.
- `fm_get_*`, `fm_ask_*`, `fm_rng_*` and `fm_best_submit` wait for the goggles' answer: a few a
  picture are fine, hundreds are not. Keep what you can in your own variables.
- All state is ordinary C variables. It lasts until the pilot chooses another game.

## Build and check on your computer

```
$KIT/modkit/sdk/build.sh . pc                 # makes build/pc/main
modkit-check . --program build/pc/main        # flies it: reads RESULT OK
modkit-check . --program build/pc/main --field area --pilot away
```

`$KIT` is where you put the ModKit repository. `modkit-check` is built once: `cmake -S $KIT/modkit -B $KIT/build/modkit
&& cmake --build $KIT/build/modkit`, and is then `$KIT/build/modkit/modkit-check`.

## Release

Set `"version"` in `mod.json`, commit, and push a tag of the same number:

```
git tag v0.1.0 && git push origin v0.1.0
```

The workflow builds the program for the goggles from that commit, flies it in the checker,
packs `fpvos-mod.zip`, has GitHub sign a record of that build, and puts the zip on the release
and on the repository's `dist` branch.

**A mod with a program of its own reaches goggles through the catalog only.** Ask to be listed
(the kit's `catalog/README.md`: one line in a pull request). The catalog's workflow proves the
build record of each release before it lists it, and the Companion puts a program on only when
the catalog lists that very file. It cannot be copied to the SD card by hand, and a pilot cannot
put it on from the repository's address alone. (A script mod can do both.)

Until it is listed, the mod is flown on your computer with the checker, in the same box.

## Safety rules (the same as every AR game)

A mod cannot see trees, wires, buildings or people. Never tell the pilot to fly low, near people,
or anywhere in particular on the ground. End `card.help` with "It cannot see trees, wires or
people." Floors and the height limit are the goggles' own and cannot be switched off.
