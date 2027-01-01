# fpvOS ModKit: architecture

How a mod gets from its author to the goggles, where it lives there, what checks it, and what its
repository must hold. For the format in full see [`MOD.md`](MOD.md); for what an AR game can call
see [`templates/ar-game/AGENTS.md`](templates/ar-game/AGENTS.md). [`GUIDE.md`](GUIDE.md) shows the same in
pictures, step by step, for an author and for those who keep ModKit.

Each part below says what it is today: **built** (in the code, with tests), **designed** (written
down, not built) or **open** (a decision not taken). Nothing here has been published: the
ModKit repository, `gehee/fpvOS_modkit`, is private, and no workflow has run there.

## The parts

```
 author's repository (GitHub)      pilot's computer                     goggles (kestrel-gnd)
 ---------------------------      ----------------                     ---------------------
 source: mod.json, main.luau,     fpvOS Companion > Mods               the mods page (hud/ar_mods_page)
   its models                     - reads the catalog (one file):      - takes a zip in parts, onto the card
 tag v1.2.0                         the versions we approved           - works out its SHA-256 and holds it
   |  our release workflow        - reads that version's zip from        against the one the release names
   v                                the mod's repository               - checks it, and keeps it
 branch dist                      - checks the zip's SHA-256           the library (armod/library)
   index.json                     - sends it over USB only when        - reads and checks every mod's list of
   v1.2.0/fpvos-mod.zip             the pilot says so                    files at each load, its models only
 Release v1.2.0 (the same zip)                                           when it is chosen
                                  or: copy the folder or the zip       the box (modhost/)
 ModKit repository (ours)         to fpvos/mods on the SD card         - the script, in a process of its own
   the reusable workflow          by hand                              the drawing (armod/scene)
   the checker, the template                                           - checks every number, draws on the chip
 Companion's repository (ours)
   the catalog, for now
```

- A mod is **released as one zip**, `fpvos-mod.zip`, made by our workflow in the author's own
  repository from a tag. The zip is named by its SHA-256.
- An AR game's rules are **a script**; nothing is built. It brings its own models.
- **We approve every version** before it is in the catalog, by its SHA-256.
- The goggles **never go to the network** for a mod. Only the Companion does, on the pilot's press.
- The goggles **trust nothing the Companion says** about what is in a zip: every check of the
  contents is done again on the goggles.
- Mods run where there is a reader for their kind. Today that is AR games on the Caddx Ascent VRX
  Pro; the other receivers have no AR yet.

## 1. Where mods are stored

**Built.**

| Place | What is there |
|---|---|
| Inside the program | The games that come with fpvOS (`mods2/<id>/` in kestrel-gnd, built in). They cannot be taken off. A newer one of a game can be put on over it (below) |
| `fpvos/mods` on the SD card | The pilot's mods. **This is their home**: an update of fpvOS does not touch the card |
| `/etc/kestrel/mods` (setting `mods_dir`) | The goggles' own memory. Mods are kept here only while there is no card to write on |
| `/etc/kestrel/mods/.programs` | The goggles' own list of the updates of the games that came with them: a mod's id and its zip's SHA-256, a line each. Never on the card |
| `fpvos/mod-saves` or, with no card, the goggles' own memory | What each mod keeps from flight to flight (`saved`) and its best results: at most 256 KB a mod. They outlive an update of the mod |

- **An update of a game that came with fpvOS** is a zip among the pilot's mods, played in that game's
  place in the panel with its options and records. All of this must be true (`Library::update`): it is a
  release of the game's own repository (`home_repo`), newer than the one that came, and its
  zip's SHA-256 is in `.programs`, where only putting it on through the Companion writes it. If not, the
  one that came is played, and the update is listed with why. So a zip copied to the card by hand never
  takes a game's place, and taking the update off brings back the one that came. The repository's name is
  the Companion's word, as it is for every release: the goggles check the SHA-256 it names, not who made it.
- One mod is one entry in the folder: a zip, or a folder. A zip is never
  unpacked: what the list shows is read (`mod.json`, the script, the cover), and the models only by the mod's own
  process, from the card, when the mod is chosen. The Companion writes `<id>.zip`; by hand any name will do.
- Beside a mod from a repository sits one hidden line, `.<file name>.from`: where it came from.
  From a release: `github:OWNER/REPO@TAG sha256:<64 hex>`. From before releases (a repository read
  file by file): `github:OWNER/REPO@<commit> TAG`.
- **Moves the goggles make by themselves**, never while armed:
  - A card appears: what is in the goggles' own memory moves to the card.
  - DVR > Format: the card's mods are taken into the goggles' memory first (as many as fit in
    8 MB, the smallest first) and go back after the format.
  - Mods from before ModKit (`ar-mods` on the card, `/etc/kestrel/ar_mods`) are moved to the new
    places once. Until that can be done they are read where they are.
- What is **not** in the mod's folder:
  - The pilot's choices for its options: a file for each game beside the mods, `fpvos/mod-settings/<mod id>.conf`
    on the SD card's recordings partition, and in the goggles' settings as `mod_<mod id>_<option id>` for while
    there is no card to write on.
  - Which AR game of the pilot's is on: the setting `ar_mod`.
  - Taking a mod off does not remove its saved options; putting it back finds them again.
- At most 64 mods are listed, the built-in ones among them.

## 2. How a mod is put on and taken off

**Built.** None of this works while the aircraft is armed.

### With the Companion (USB)

1. The pilot picks a mod from the catalog, or gives a repository's address, and the Companion
   looks it up (section 4 says what it reads).
2. It shows a card: name, version, kind, author, repository, tag, the zip's SHA-256, whether
   we approved it, and how it differs from the one on the goggles.
3. Only when the pilot presses does it go over, on the same link as the HUD layout:

   ```
   mods: begin SIZE CRC                             the zip's size and CRC-32
   mods: part N                                     base64, a part of the zip, in order
   mods: from github:O/R@TAG sha256:<64 hex>        the release it is
   mods: install                                    checked, then kept
   ```
4. The parts go straight onto the SD card, as `.coming.zip.new`, never whole into memory. The goggles work out the
   SHA-256 of what came; if the release names another, nothing is put on. Then they check the mod (section 3),
   rename the file to `<id>.zip`, and read their mods again. A mod of the same id is replaced. One that fails is
   deleted, and the reason comes back in words.

A zip is 32 MB at the most; with no SD card 4 MB, in the goggles' own memory (`most:` in the goggles' list says which).

### By hand

Copy the folder or its zip to `fpvos/mods` on the SD card. The goggles read it
the next time they read their mods: at start, and each time the MODS list is opened in the AR panel. A folder is at most
16 MB; a larger mod goes on as its zip.

### Taking off

| From | How |
|---|---|
| The Companion | Remove, then confirm. It sends `mods: delete ID MARK`; the goggles refuse if the mod changed since the list was read |
| The goggles | AR panel > MODS: Left on the mod, twice |
| By hand | Delete it from the card |

If the mod was on, the game stops. Turning a mod on and off without removing it is the AR panel's
job (or `mods: choose ID` from the Companion).

### Updates

Nothing updates by itself. The Companion says a listed mod has a newer version when the catalog has one, so only versions we
approved. For a mod that is not listed it looks in the mod's own `dist/index.json`. The pilot still decides.

## 3. How a mod is verified

What protects the pilot is, in this order:

1. **The box.** A mod has very few tools, whatever it is and wherever it came from.
2. **The checks on the goggles**, in full, at every load.
3. **Our look at each version** in the catalog: what it is, and what it does in the air.
4. **The release.** A zip is named by its SHA-256, and GitHub's record says which source and which workflow built it.

### Checked when it arrives, and again at every load

**Built.** Every mod is read and checked each time the goggles read their mods, so one copied to
the card by hand gets the same checks as one sent by the Companion. The rows marked (C) are for the
Companion's way only.

| Check | Refused when |
|---|---|
| It came whole (C) | Size or CRC-32 of the zip is not what was announced |
| It is the release it says (C) | The SHA-256 of the zip is not the one in `mods: from` |
| The zip is plain | A path that is absolute, has `..`, a backslash or a character outside `A-Z a-z 0-9 _ - . /`; a link; two names that differ only by case; a password; zip64 or a split zip; any packing but stored and deflate; a file that unpacks to more than it says or over 100 times its packed size |
| It is not too large | Over 32 MB the zip, 400 files, 64 MB in all unpacked, 32 MB a model or a picture, 2 MB any other file; a script over 256 KB, scripts over 1 MB in all; `mod.json` over 32 KB |
| `mod.json` is right | Not JSON, a needed key missing, a value out of range. An unknown key is only noted |
| Its kind is taken here | A theme today, or a kind this fpvOS does not know: listed with a plain reason, never used |
| It is for these goggles | `devices` lists neither the receiver nor its chip |
| It fits this fpvOS | It asks for a newer API or a feature (`uses`) the goggles do not have |
| Its id is its own | The id of a game that came with the goggles, unless it is an update of that game (below). Sent by the Companion, a mod replaces the pilot's mod of the same id; two of one id on the card are listed and the second is not used |
| Nothing of ours is taken | A settings page of the goggles' own that it may not have. There is one, the courses' page, for a mod with `"uses": ["courses"]` |
| A theme runs no code | A `.luau` file or an `"engine"` key in a theme |
| It loads (C) | The script is loaded once in its box before the mod is kept; one that would be stopped is not put on |

### While it runs

**Built; run on goggles in simulation, not flown.** The script runs in a process of its own (`modhost/`, a program of ours that
comes with fpvOS). The goggles' program never reads a mod's `.glb`, `.png` or `.jpg`: that is done in the mod's process, which
hands over plain corners and pixels.

```mermaid
flowchart LR
  subgraph BOX["The mod's own process, in its box"]
    S["main.luau"] --> L["List of things:<br/>which model, where, how large"]
    F[".glb, .png"] --> P["Corners and pixels"]
  end
  subgraph G["The goggles' program"]
    C["Checks every number"] --> D["Graphics chip"]
  end
  L -- "memory in common" --> C
  P -- "in pieces, before the flight" --> C
  D --> V["Over the live video"]
```

- The goggles copy a list before they look at it, and check each number: a list that is changed while it is read
  does no harm.
- They do not wait for a list. When it is late they draw the last one, moved on. No answer for half a second
  ends the mod.
- **They do not judge where a thing is.** Nothing is held up from the ground, inside the field or out of the view. That is
  the author's to decide, and looked at when we approve a version. What they do hold to: the HUD and its warnings are on top, and
  the pilot takes the mod away by holding the button.
- Over 30,000 triangles or 150 pieces in a picture, the farthest things are left out.
- **Flown through, flown into, the line of fire**: worked out in the mod's process, from its own models. The goggles have no part in it.
- **Animations** are worked out by the mod's process while it loads: so many places a second of each joint. The
  goggles get plain figures, and the graphics chip moves the corners by them (`armod/scene_skin.hpp`).
- **Shapes made in flight** go through the same check as a model, so much of them in one picture.
- **Shaders** are the one thing of a mod's that runs on the chip. Its text is read first (`armod/shader.cpp`): no loop
  without a written end, nothing looked up outside of its picture, and a count of its steps. Then all of a mod's
  shaders are built and timed in a process of their own (`kestrel-gnd --try-shaders`, `app/shader_trial.cpp`), so a
  text that breaks the driver breaks it there. Only then do the goggles build them, one in each picture, before
  the flight. While flying, what they may take of a picture is counted, and the farthest things go without theirs.
- The lens, the depth and how much a thing covers are the goggles' own part of every shader.

The walls of the box (`armod/program`):

| Wall | What it is |
|---|---|
| A process of its own | When it crashes or hangs, the goggles do not |
| Names of its own | New namespaces: no network, no other process to see, an empty read-only folder for a disk. The mod's zip is handed to it open, to read |
| Nobody | Its user is `nobody`, and it can gain nothing (`no_new_privs`) |
| Few system calls | A list (seccomp): the one line it was given, memory, the clock. Every other call is refused: no file, no socket, no second process |
| Memory | A cap it cannot lift |
| Its turn | After the goggles' own work at the processor (nice 10): one that never rests has only what the video and the HUD leave |
| Time | Its answer is waited for 1 ms a picture. A late one is used a picture later; one owed for half a second ends the mod |

On goggles a wall that cannot be put up means the mod is not run. A mod that fails is stopped for good: the pilot reads `MOD STOPPED`, and
the plain picture stays.

### Where it came from

**Built in the Companion and the kit's tools; never run against GitHub** (tests use a made-up one).

- A release is made by **our workflow**, called from a short file in the author's repository, at a
  tag. It checks the tag against `"version"`, flies the mod in the
  checker, packs the zip, asks GitHub to **sign a build record** (an attestation) for that zip,
  attaches the zip to the Release and commits it to the `dist` branch.
- The zip is the same bytes whoever packs the same files (every entry stored, a fixed order and
  date). So the Companion can pack the files as they are at the tag and see that it gets the release's SHA-256: the
  release is its source.
- GitHub's build record says which repository, which tag and which workflow made the file. Our catalog tool verifies it in
  full (`gh attestation verify`): signed by our release workflow, for that repository, that tag and that commit, and by
  **a tagged release of the kit**. The workflow's file name alone is not enough: an author's workflow can name any commit
  GitHub finds under our repository's name, a changed copy in somebody's fork too. A fork has no tag in our repository.
- The goggles keep `OWNER/REPO`, the tag and the SHA-256, and show them.
- The **mark** (8 hex digits over the mod's file names and contents) still tells a changed mod
  from an unchanged one; it is for the taking-off request, not a proof of anything.

What this does **not** give, said plainly:

- The goggles check that the zip is the one the Companion named. They cannot check that the
  Companion told the truth about where it came from.
- A mod copied by hand has no origin at all.
- We can miss something when we approve a version. The box is the protection.
- A mod from a repository's address or the SD card was looked at by nobody but its author. The Companion says so.

### Before it is given out

**Built.** `modkit-check` reads the mod as the goggles do, then flies an AR game with a made-up
quad (open field, play area, room; a pilot who hits the targets, hovers, or flies away) and writes
down every event, every word the pilot would read, what the mod cost and how long its answers took.

## 4. What a repository must hold, and what a release is

**Built** for AR games. One repository is one mod.

```
my-mod/                       the repository
  mod.json                    needed, at the top
  main.luau, *.luau           its rules
  sounds.json, sounds/*.wav   its sounds, if it brings any
  assets/                     its models and pictures
  src/                        what they were made from (never in the zip)
  README.md, LICENSE
  .github/workflows/release.yml    ten lines that call our workflow

fpvos-mod.zip                 a release: what the goggles get
  mod.json                    first
  main.luau, *.luau
  sounds.json, sounds/*.wav
  assets/ README.md LICENSE
```

`mod.json`, the keys every kind has:

```json
{
  "format": 1,
  "kind": "ar-game",
  "id": "my-mod",
  "name": "MY MOD",
  "version": "1.0.0",
  "author": "",
  "licence": "MIT",
  "devices": ["soc:rk3568"],
  "settings": []
}
```

An AR game adds `"engine": "luau"`, `"api": "2.0"`, and what the pilot
reads (`card.help`, `ready`, `how`, `best`), how it plays (`plays`) and what it needs (`uses`).

The release, on the mod's own repository:

```
tag v1.2.0                    the number is mod.json's "version"
branch dist                   index.json                  every release, newest first: version, tag, commit,
                                                          zip, sha256, size, api, engine, devices, chips, date
                              v1.2.0/fpvos-mod.zip
                              v1.2.0/fpvos-mod.json       that release's entry
GitHub Release v1.2.0         the same fpvos-mod.zip, for people
```

- **Why a branch.** The Companion is a web page with no server of ours behind it. GitHub does not
  let a page read a Release's files, but it does let a page read a file on a branch. So the
  workflow puts the same zip in both places: the Release for people, the branch for the Companion.
- A version's folder on `dist` is written once and never again.
- **The zip, exactly**: every entry stored; `mod.json` first, then the names in byte order; every
  date 1980-01-01. The kit's packer (`modkit/tools/pack.mjs`), the Companion and the goggles' test
  are held to the same example (316 bytes, SHA-256 `6936ee06...746c6`).
- Left out of the zip: names that start with a dot, `src build shots screenshots docs test tests
  node_modules`, and pictures, videos and archives. The one picture kind that goes in is the mod's
  cover: `cover.jpg` and `cover-<option>-<n>.jpg`, beside `mod.json`.
- **Public, on GitHub.** The Companion cannot read a private repository.
- A repository **without** a `dist` branch still works: the Companion reads it at a
  tag, file by file, and packs the zip itself.

Never in a mod: a recording of a real flight, a place, a name.

### The catalog

**Built as tools and tests; not published.** The catalog is in the fpvOS Companion's own
repository and goes out with its page.

```
Companion's repository
  tools/mods-list.json     by hand: a line a repository, its level, and each version we approved with its SHA-256
  mods/catalog.json        made from it with modkit/tools/catalog.mjs
  mods/pictures/           each mod's cover
```

- `catalog.mjs` reads each listed repository's `dist/index.json`. A release that is approved, and whose zip still has that
  SHA-256, goes into the catalog. A newer one is checked (size, SHA-256, the checker, the build record) and named as waiting for us:
  its author has nothing to ask for.
- For a listed mod the Companion offers the catalog's versions only, also when the pilot gives its address. Levels: **Official** (ours),
  **Listed** (somebody else's), and anything else by its address, marked as not looked at by us.
- Nothing is counted and nothing is reported: no installs, no usage.
- **Taking a mod back.** `"withdrawn"` on the mod's line in the list: versions, or `"all"` for every
  release, those to come too. The mod stays in `catalog.json` with what is left to give, and the
  Companion says so to a pilot whose goggles have a version that was taken back. It cannot do more:
  goggles never go to the network, so no mod can be switched off from afar.

## 5. Kinds, the API, and how both grow

**Built** for AR games; the rest is designed or open.

| Kind | Tools | State |
|---|---|---|
| `ar-game` | A script in a box, with its own models: draws in the world, reads the flight, plays sounds, takes the pilot's button | Built |
| `theme` | Data only, no code | Named: the goggles list one and say it comes later. Designed |
| sound pack | Data only | Designed, first after launch |

- Each kind has its own reader, its own limits and its own tools. A kind never gets another's.
- **The API is 2.0**, and a mod says which one it was written for.
  - The second number goes up when something is added. A mod for 2.0 runs on 2.3.
  - The first goes up only when something is taken away. The goggles then carry the old one beside
    the new for a time we say in advance.
  - Where a later change would alter how an existing game plays, the rule is that the goggles
    choose the behaviour by the API the mod states, so an old mod plays as it always did.
- **Old goggles, new mod**: a kind, an engine or a feature the goggles do not know is listed as
  `NEEDS A NEWER fpvOS` and not used. It is never an error, and it can be taken off. The Companion
  reads what the goggles take (`takes.`, `engines:`, `api:`) and offers only what they can run.
- **Off limits to every kind, now and later**: radio power, country limits and link settings;
  updates of fpvOS and the network; the critical warnings (battery, link, heat); the height
  limit and the play area as the pilot set them.

## Not built, not checked, and open

- **Nothing has run on GitHub.** The workflow is a file; who may merge into the list is open.
- **No mod has flown.** The drawing, shaders, crowds and shapes ran on a VRX Pro over a test video, with a made-up flight.
- **32 MB over USB**: the time it takes is not measured.
- **C programs**, for rules a script is too slow for: later.
- **The ModKit repository is a copy** made by `tools/export.sh` from the goggles program's tree. The checker builds from
  that copy alone (a test holds the copy to what the checker names and includes); it is still private.
- **Themes and sound packs**: designs only.
- **Other chips**: the receivers without AR run no AR game of any kind.
