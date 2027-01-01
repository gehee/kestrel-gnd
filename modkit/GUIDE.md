# How fpvOS ModKit works

Two parts: [for those who make a mod](#part-1-making-a-mod) and
[for those who keep ModKit](#part-2-keeping-modkit). Never made one? Start with [`FIRST-MOD.md`](FIRST-MOD.md). Every rule and limit is in
[`MOD.md`](MOD.md), every call of an AR game in
[`templates/ar-game/AGENTS.md`](templates/ar-game/AGENTS.md), and how the checks work inside in
[`ARCHITECTURE.md`](ARCHITECTURE.md).

**Not published yet.** The parts marked with a dashed line in the diagrams start when the ModKit
repository is public. No workflow has run there so far. Today a mod can be of one kind: an AR game.

## The whole of it

```mermaid
flowchart TD
  M["Author's repository<br/>mod.json, main.luau, models"]
  K["ModKit repository (ours)<br/>release workflow, checker"]
  D["Its dist branch<br/>one zip a release"]
  C["Companion repository (ours)<br/>the page and the catalog"]
  B["fpvOS Companion<br/>in the pilot's browser"]
  G["Goggles<br/>check it again, run it in a box"]
  M -. "push a tag" .-> K
  K -. "checks, flies, packs" .-> D
  D -. "each version:<br/>we look at it, and list it" .-> C
  C -- "approved versions" --> B
  D -. "the zip" .-> B
  B -- "USB, when the pilot says so" --> G
```

Four things hold everywhere:

- **An author owns their mod.** It lives in their repository. We keep a list of addresses, not copies.
- **The pilot decides.** Nothing is put on or updated by itself, and nothing is counted or reported.
- **The goggles trust nobody.** They check every mod again, at every load, and run it in a box.
- **We approve every version in the catalog**, the first and each update. The box protects the pilot, whatever we missed.

---

# Part 1: making a mod

## From an idea to other pilots

```mermaid
flowchart TD
  T["Copy the template<br/>set id and name in mod.json"] --> W["Write the rules in main.luau"]
  W --> K{"modkit-check"}
  K -- "something to put right" --> W
  K -- "RESULT OK" --> S["Copy the folder to fpvos/mods<br/>on your SD card, and fly it"]
  S -- "change something" --> W
  S --> R["Push it to a public GitHub repository"]
  R -.-> V["Set the version, push tag v1.0.0"]
  V -.-> F["The release workflow checks it<br/>and makes the zip"]
  F -.-> L["Ask to be listed, once:<br/>one line in a pull request"]
  L -.-> Y["We look at the version"]
  Y -- "something to put right" --> W
  Y -- "approved" --> O["It is in the catalog"]
```

| Step | What you do |
|---|---|
| **Start** | `cp -r modkit/templates/ar-game ~/my-mod`. Give it an `id` of its own: not one of a game that comes with fpvOS (the checker notes it, and a release with one fails) |
| **Write** | `main.luau`, and its models in `assets/`. With an assistant, open the folder and ask for the game you want: `AGENTS.md` tells it the rest |
| **Check** | `modkit-check . --pictures shots`, then look at the pictures. It flies your mod with a made-up quad |
| **Try** | Copy the folder to `fpvos/mods` on the SD card, then open MODS in the AR panel |
| **Share** | A public repository. A pilot who has its address can put it on: the Companion says that we have not looked at it |
| **Be found** | Add the topic `fpvos-mod` to the repository on GitHub: pilots look for mods at <https://github.com/topics/fpvos-mod>. Anybody can use the topic, so it says nothing about a mod being checked |
| **Release** | Set `"version"`, commit, `git tag v1.0.0 && git push origin main v1.0.0` |
| **Be listed** | See [`catalog/README.md`](catalog/README.md) |
| **Update** | Raise `"version"` and push the new tag. No new request: our tool finds it, and pilots get it once we have looked at it |

## What we look at

There are no rules in the goggles on where a mod puts things. When we approve a version we ask:

- Is it what it says? Is it the author's own work, or something they may give away?
- Does it lead a pilot low, near people, or to a place on the ground?
- Can the pilot still see where to fly?
- Is there a real place, a recorded flight or a name in it?

The answer to a version we do not take is in the pull request, or in an issue in your repository.

## What happens when you push a tag

This is `mod-release.yml`, our workflow. The ten lines in your `release.yml` call it.

```mermaid
flowchart TD
  G["Tag v1.0.0"] --> K["1. Kit: which ModKit release did you pin?"]
  K --> B["2. Pack: is the tag the version?<br/>Make the zip"]
  B --> C{"3. Check: flown on<br/>two fields by three pilots"}
  C -- "any flight fails" --> N["Nothing is published.<br/>Raise the version, tag again"]
  C -- "all pass" --> P["4. Publish, with a signed build record"]
  P --> R["GitHub Release<br/>for people"]
  P --> D["dist branch<br/>for the Companion"]
```

- A version is released once. To change anything, raise the number.
- The same files always make the same zip, so a zip can be compared with its source.
- Your mod's code never runs in the job that signs and publishes.

## What the goggles do with it

```mermaid
flowchart TD
  Z["A zip or a folder"] --> C{"Is it right?<br/>size, names, mod.json,<br/>these goggles, this API"}
  C -- no --> X["Listed with the reason, not run"]
  C -- yes --> L["Chosen: its models are read<br/>from the SD card"]
  L --> R["Runs in its box while you fly"]
  R -- "an error, too much memory,<br/>no answer for half a second" --> S["MOD STOPPED<br/>the plain picture stays"]
```

The script runs beside the goggles' program, in a process of its own. The goggles wait 1 ms for its answer in each picture; a
later one is used a picture later, and things move on by themselves until then. What it draws has a limit: 30,000 triangles in a
picture. Over it the farthest things are left out. The checker shows both, on your computer: the goggles are several times slower.

---

# Part 2: keeping ModKit

## What is where

```mermaid
flowchart TD
  subgraph KG["kestrel-gnd: all the work is done here"]
    E["armod/ and ar/<br/>engine and box"]
    O["mods2/<br/>games that come with fpvOS"]
    T["modkit/<br/>pages, templates, tools"]
  end
  E --> I["fpvOS image"]
  O --> I
  T -. "export.sh" .-> W["ModKit repository<br/>a copy, never edited, tagged v1.0.0"]
  W -. "authors pin a tag" .-> AU["Authors' repositories"]
  subgraph CO["fpvOS Companion repository"]
    LI["tools/mods-list.json<br/>by hand: each version we approved"] -- "catalog.mjs" --> CA["mods/catalog.json"]
  end
  AU -- "pull request: one line,<br/>and each new release" --> LI
  CA -- "goes out with the page" --> PI["Pilots"]
```

- The ModKit repository is a **copy** made by `tools/export.sh`. A change made there is lost at the
  next export: take a pull request over to `kestrel-gnd` and export again.
- The games in `mods2/` come with fpvOS. A newer one of a game can go out between two releases of fpvOS:
  see [A newer version of a game that comes with fpvOS](#a-newer-version-of-a-game-that-comes-with-fpvos).
- The catalog is in the Companion's repository for now. `workflows/catalog.yml` is for the day it
  moves to the ModKit repository: a timer then does what is done by hand below.

## What you do, and when

| When | What | How long it stays in your hands |
|---|---|---|
| Somebody asks to be listed | Look at the version, merge one line with it, make the catalog, publish the Companion | Once a mod |
| A listed mod has a new release | `catalog.mjs` names it as waiting: look at it, write it in the list, make the catalog again | Each release. Until then pilots keep the one before |
| A game that comes with fpvOS gets better | Release it from its own repository, make the catalog | When you want to |
| A mod goes wrong | Take it back (below) | At once |
| The kit or the API changes | Test, export, tag | With an fpvOS release |

You never build, host or update anybody's mod.

## Listing a mod, and its new releases

```mermaid
flowchart TD
  Q["Pull request:<br/>one line in mods-list.json"] --> M
  N["A listed mod has a new release"] --> M["Run catalog.mjs"]
  M --> C{"For each release that is not approved:<br/>right size and SHA-256?<br/>passes every flight?"}
  C -- no --> O["Left out, with the reason"]
  C -- yes --> W["Named as WAITING,<br/>with its SHA-256"]
  W --> H{"Look at that very zip:<br/>is it what it says?<br/>can the pilot see? nothing low?"}
  H -- no --> A["Say why. What was listed stays"]
  H -- yes --> J["Write its version and SHA-256<br/>in mods-list.json, run catalog.mjs again"]
  J --> D["Commit the list, the catalog and<br/>mods/pictures, push next, look at /next/,<br/>then main: pilots have it"]
```

From the Companion's folder, with `kestrel-gnd` beside it:

```bash
cmake -S ../kestrel-gnd/modkit -B ../kestrel-gnd/build/modkit && cmake --build ../kestrel-gnd/build/modkit
node ../kestrel-gnd/modkit/tools/catalog.mjs --list tools/mods-list.json --out mods/catalog.json --check-cmd ../kestrel-gnd/build/modkit/modkit-check
```

- **Nothing gets into the catalog by itself.** A version is approved by its SHA-256: what you looked at is what is listed.
- Look at the zip, not at the repository: `modkit-check fpvos-mod.zip --pictures shots`, read `main.luau`, fly it if you can.
- If the file of an approved version changes, the Companion refuses it: the SHA-256 is no longer the one in the catalog.
- `"official"` is for our own mods, `"listed"` for everybody else's. How a line looks, and how a build record is
  checked: [`catalog/README.md`](catalog/README.md).

## Taking a mod back

```mermaid
flowchart TD
  B["A mod is bad"] --> W{"How bad?"}
  W -- "one release is broken" --> V["withdrawn: the version<br/>The author's next one waits for you as usual"]
  W -- "the mod or its author<br/>is not to be trusted" --> L["withdrawn: all<br/>Nothing of it is offered again"]
  V --> C["Make the catalog, publish the Companion"]
  L --> C
  C --> N["Nobody can put it on from the catalog"]
  C --> S["Who has it reads in the Companion:<br/>taken out of the catalog, better take it off"]
```

```json
{ "repo": "you/your-mod", "level": "listed", "approved": { "1.0.0": "..." }, "withdrawn": ["1.1.0"] }
{ "repo": "you/your-mod", "level": "listed", "withdrawn": "all" }
```

- **Do not delete the line.** Then nobody who has the mod is told.
- **There is no way to switch a mod off from afar**, and that is on purpose: goggles never go to the
  network. A pilot reads the warning only when they open the Mods page of the Companion with the goggles
  connected. For something dangerous, say it where pilots are as well.
- A mod can still be put on from its repository's address. That part is GitHub's to close.
- When the fault is in the box itself, the answer is an fpvOS release.

## A newer version of a game that comes with fpvOS

```mermaid
flowchart TD
  G["Change the game in kestrel-gnd mods2/<br/>and raise its version"] --> R["Copy it to its own repository<br/>gehee/fpvOS_mod_ar_&lt;name&gt;, tag it"]
  G --> F["It is in the next fpvOS"]
  R --> L["Listed as official:<br/>make the catalog, publish the Companion"]
  L --> P["Pilots: Update in the Companion"]
  P --> Q{"From that repository,<br/>and newer than the one that came?"}
  Q -- no --> N["Refused: the game that came is played"]
  Q -- yes --> Y["Played in its place,<br/>with its options and records"]
  Y -- "taken off, or it cannot be read" --> N2["The one that came is played"]
  Y -- "an fpvOS that comes<br/>with as new a one" --> N2
```

- **The repository's name is in the goggles' program**: `gehee/fpvOS_mod_ar_` and the game's id, without
  a leading `ar-` and with `_` for `-` (`home_repo` in `armod/library.cpp`). Do not rename or give away one of them:
  whoever has it can release updates of our games.
- Raise the version in `mods2/<id>/mod.json` with every change. Goggles compare the numbers and nothing else.
- Keep the ids of a game's options, or pilots lose what they set.
- An update asks for a public repository.

## Changing the kit or the API

```mermaid
flowchart TD
  C["Change in kestrel-gnd"] --> Q{"What does it do<br/>to mods already out?"}
  Q -- "nothing: a fix, a page" --> T
  Q -- "adds a call or a thing" --> M["Second number up: 2.0 to 2.1<br/>and the page AGENTS.md"] --> T
  Q -- "changes how an old mod plays" --> G["Keep the old way for mods<br/>that say the older API"] --> T
  Q -- "takes something away" --> X["First number up: 3.0<br/>carry 2.x beside it for a time said in advance"] --> T
  T["Tests: the recorded games<br/>must play as they did"] --> R["fpvOS release first:<br/>goggles that know the new API"]
  R --> E["Companion no later than fpvOS"]
  E -.-> K["export.sh, commit, tag the kit"]
  K -.-> A["Authors pin the new tag<br/>when they want to"]
```

- The API's number is `kApiText` in `armod/package.hpp`. A mod for 2.0 runs on 2.3; one that asks for
  more than the goggles have is listed as `NEEDS A NEWER fpvOS`.
- **Names cannot change after the first tag.** Read `AGENTS.md` once more before it.
- Tag the kit only after the fpvOS release that has the same API. An author would otherwise release
  mods that no goggles can run.
- Never move or delete a kit tag: authors pin it, and a build record counts only when its
  workflow was one of them.

## Publishing ModKit, once

It is at [`gehee/fpvOS_modkit`](https://github.com/gehee/fpvOS_modkit). The name and the pinned actions are filled in.

1. `node --test modkit/tools/test/*.test.mjs`, then `bash modkit/tools/export.sh <new folder>`. Commit
   that folder and push it as `main`.
2. Make the repository **public**. While it is private only your own private repositories could call its workflow (and
   only once Settings > Actions > General > Access allows it), and GitHub signs no build record for a
   private repository of a personal account.
3. Tag it `v1.0.0`: the templates call that tag. Not before the ten games that come with fpvOS have been moved to API 2.0 and flown.
4. Make one mod of ours from the template, in a public repository, and release it. That is the first time
   the workflow runs: read each job's log, then list the mod and put it on goggles through the Companion.
5. Only then tell people.

Until then a mod works without any of it, from its repository's address or the SD card. Only the
catalog waits.

For each later release of the kit: export again over a clone of the repository, look at what changed,
commit, push, and tag the next number.
