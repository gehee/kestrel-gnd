# What every mod has

This page is for every kind of mod in fpvOS ModKit. What only one kind has is on that kind's own
page ([AR games](templates/ar-game/AGENTS.md)).

A mod is **a folder with `mod.json` at its top**. The same folder is its git repository, and a zip
of it is the mod as a file. Nothing is compiled, and nothing is installed into fpvOS itself: the
goggles read the folder, check it, and use it or say why not.

```
my-mod/
  mod.json        what it is
  ...             the kind's own files (an AR game: main.luau)
  cover.jpg       its picture, for the goggles' AR page
  assets/         an AR game's own models and pictures: .glb, .png, .jpg (MODELS.md)
  src/            what they were made from, if you like: it stays in the repository
  sounds.json     an AR game's own sounds ("Sounds" below), and sounds/*.wav
  README.md       for the pilot: what it is, how it is used
  LICENSE
```

## `mod.json`: the keys of every kind

```json
{
  "format": 1,
  "kind": "ar-game",
  "id": "my-mod",
  "name": "MY MOD",
  "version": "0.1.0",
  "author": "",
  "licence": "MIT",
  "devices": ["soc:rk3568"],
  "settings": []
}
```

| Key | | |
|---|---|---|
| `format` | needed | `1` |
| `kind` | needed | `"ar-game"`, `"theme"`. |
| `id` | needed | 2 to 32 of `a-z 0-9 -`. The mod's name for the goggles: its file, its saved options. Yours alone: never one of a game that came with the goggles, nor one that is in the catalog |
| `name` | needed | As the pilot reads it, capitals, 24 at the most |
| `version` | needed | Three numbers, `1.0.0`. Raise it with every change you give out |
| `author`, `licence` | | 48 at the most each. `license` is read too |
| `devices` | needed | Where it may run: receivers by name (`caddx-ascent-vrx-pro`), or by chip (`soc:rk3568`). The goggles refuse a mod that does not list them, so list only what you have tried |
| `page` | | Kept for later: its page in the Companion. Nothing reads it yet; the checker refuses a wrong form |
| `settings` | | The pilot's options, 8 at the most: [Options](templates/ar-game/AGENTS.md#options). The goggles draw them and keep what was chosen |

Everything else in `mod.json` is the kind's own. A key nobody reads is said by the checker and is
no error.

## Its picture

An AR game has a large picture on the goggles' AR page: `cover.jpg`, beside `mod.json`.

- A JPEG, **1280 x 720** (16 to 9). The least is 320 x 180, the most 1280 x 720 and 400 KB; 30 to
  60 KB looks good.
- The game's name and what it is are written over its left third, and it fades out at its left and
  its foot: put what matters right of the middle. No words in it.
- An option that is a choice can have a picture for each of its values: `cover-<option>-<n>.jpg`,
  n from 0, is shown while the option has that value (`cover-world-1.jpg`). `cover.jpg` is for all
  the others.
- Draw it, or take one of the checker's pictures (`--pictures`) of the made-up flight. Never a
  picture of a real flight, a place or a person, and strip what a camera writes into it.

`cover.jpg` is also the mod's picture in the fpvOS Companion's catalog, once it is listed.

A mod without one is shown with a drawing. One the goggles cannot show is left out, the checker says
why, and the mod is played all the same.

## Sounds

An AR game brings its own sounds, in its folder. The goggles have the player and a set of their own; a
game without sounds plays those, by the names in the template's `AGENTS.md`.

```
your-mod/
  sounds.json        each sound by its name: a recipe the goggles make it from, or a file
  sounds/hit.wav     a file. One that sounds.json does not name is a sound of its own name ("hit")
```

- They play over HDMI: on the screen's speakers, or headphones on it. The goggles' beeper is for
  battery and other warnings alone, and the games go quiet for each of those. The pilot sets how loud.
- A file is a `.wav` of 16-bit samples or IMA ADPCM (a quarter of the size, and it sounds nearly the
  same), one or two channels, 8000 to 48000 samples a second:
  `ffmpeg -i in.wav -ar 32000 -ac 1 -c:a adpcm_ima_wav sounds/hit.wav`
- 32 sounds, 1 MB a file, 10 s each (a loop 30 s), and 16 MB in all once unpacked to 48 kHz stereo:
  a second takes 188 KB, whatever its file does.
- One that cannot be played is left out, the checker says why, and the game is played all the same.
- Only sounds you made or may give away. No recording of a place or a person.

How a recipe is written, and how a script plays, changes and makes sounds: `AGENTS.md`, "sound".

## Limits of the package

| | |
|---|---|
| The zip | 32 MB, also when sent by the Companion over USB. It is kept on the SD card and read from there |
| Files | 400, and 64 MB in all once unpacked. A `.glb`, `.png` or `.jpg` under `assets/` 32 MB, any other file 2 MB |
| As a folder | 16 MB: a larger mod goes onto the card as its zip |
| Names | `A-Z a-z 0-9 _ - . /`, 120 at the most, no links, nothing that points outside the folder |
| Left out | Files and folders that start with a dot (`.git`); at the top the folders `src`, `build`, `docs`, `shots`, `screenshots`, `test`, `tests`, `node_modules`; pictures that are neither a cover nor under `assets/`, `.gif`, `.webp`, films and archives |

Goggles with no SD card keep a mod of up to 4 MB in their own memory. Each kind adds its own limits
([an AR game's](templates/ar-game/AGENTS.md#limits)).

## Each kind has only its own tools

- An **AR game** runs a script in a closed box. It draws its own models into the world and reads the flight. It can
  play sounds and take the pilot's button while it is on. It has no file, no
  network, and no setting of the goggles; how loud it is, is the pilot's, and no game sound is ever
  heard over an alarm.
- A **theme** is data. It runs no code: a `.luau` file or an `"engine"` key in one is refused.

**Off limits to every mod, of every kind, now and later:**

- radio power, country limits and every link setting
- updates of fpvOS, and the network
- the critical warnings (battery, link, heat): they stay the goggles' own, readable and audible
- the height limit and the play area as the pilot set them: a game reads them and cannot change them

**What a game does in the air is its author's to decide.** The goggles hold no thing up from the ground, inside the field or
out of the view. We look at that when we approve a version for the catalog: is it what it says, does it lead a
pilot low, can they still see where to fly? A mod cannot see trees, wires or people.

## A kind the goggles do not know

fpvOS will get more kinds. Goggles with an older fpvOS read such a mod as far as the keys above,
list it by its name with a plain reason (`NEEDS A NEWER fpvOS`; for a theme today
`THEMES COME WITH A LATER fpvOS`), and do not use it. It can be taken off like any other. The
checker says the same and ends with 3.

## A mod as a repository

One repository is one mod, with `mod.json` at its top. That is all a pilot needs to give the fpvOS
Companion: `https://github.com/you/your-mod`.

- **A version is a release, and a release is one zip.** Set `"version"`, commit, and push the tag
  of the same number (`v1.0.0`). The workflow file that comes with the template
  (`.github/workflows/release.yml`) calls ours, which checks the mod, flies it in the checker,
  packs `fpvos-mod.zip`, has GitHub sign a record of that build, attaches the zip to the GitHub
  Release and puts it on the repository's `dist` branch, where the Companion reads it.
- **What is put on is that zip.** It is named by its SHA-256. The Companion checks it, the goggles
  check it again, and both show the repository, the tag and the SHA-256. Nothing is ever put on
  or updated by itself.
- **A mod needs no release to be tried**: a repository without a `dist` branch is read at
  its highest version tag (or its default branch), file by file. The Companion says that we have not looked at it.
- **The catalog.** To be offered in the Companion's catalog, ask with a pull request on the
  fpvOS Companion's repository: one line in `tools/mods-list.json` ([`catalog/README.md`](catalog/README.md)). We look at each version, the first and every
  update, and only versions we approved are offered. For an update you do nothing but release it: our tool finds it and names it to us.
- **Updates are asked for.** The Companion says there is a newer approved version; the pilot decides.
  Nothing is counted and nothing is reported, to us or to GitHub.
- How all of it fits, and what each check does and does not prove: [`ARCHITECTURE.md`](ARCHITECTURE.md).
- A public repository only: the Companion is a web page and has no account to read a private one.
- Keep other pictures, recordings and notes out of the mod's folder or in `docs/` and `shots/`: they are
  left out. Never put a recording of a real flight, a place or a name in a mod.

## Check it

```
modkit-check .
```

It reads the mod as the goggles do. Fix everything it says before you give the mod out.
