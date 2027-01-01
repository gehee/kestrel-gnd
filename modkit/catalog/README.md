# The fpvOS ModKit catalog

The catalog is the list of mods in the fpvOS Companion's Mods tab. We look at every version of
every mod before it is in there.

```
you push a tag  ->  your release  ->  our tool finds it  ->  we look at it  ->  the Mods tab
   v1.1.0           (dist branch)     and checks it          and approve it     offers it
```

It is in the Companion's own repository:

| File | What it is |
|---|---|
| `tools/mods-list.json` | The listed repositories and the approved versions. Changed by hand, by pull request |
| `mods/catalog.json` | What the Companion reads. Made by `modkit/tools/catalog.mjs`, never by hand |
| `mods/pictures/` | Each mod's picture: the `cover.jpg` of its highest approved version. Made by the same tool |

## For authors

### Ask to be listed

1. Release your mod with the workflow of the template (`.github/workflows/release.yml`): push a
   tag like `v1.0.0`. Your repository then has a `dist` branch with the zip.
2. Open a pull request on the Companion's repository that adds one line to
   `tools/mods-list.json`:

   ```json
   { "repo": "you/your-mod", "level": "listed" }
   ```

We look at the mod and put the approval in the line. One repository is one mod. Its id must not be
the id of a listed mod or of a game that comes with fpvOS.

Add the topic `fpvos-mod` to your repository too. Pilots find mods by it at
<https://github.com/topics/fpvos-mod>, listed or not. It does not put a mod in the catalog.

### Release an update

Push the next tag. That is all: our tool finds the new version and tells us that it waits. Until we
approve it, the Companion keeps offering the version before.

### What a mod must be

- A script mod for API 2.0 with its own models. A program of its own (C, C++) and mods for API 1.x
  are not taken: the packer refuses them.
- 32 MB at the most, as a zip. All its files together, unpacked: 64 MB.
- More than 4 MB needs an SD card in the goggles. The Companion says so to the pilot.

### Without the catalog

A pilot can paste the address of any repository in the Companion. The Companion then says that we have
not approved that mod.

## What we look at

- It is what it says it is.
- It holds no recording of a real flight, no place and no name of a person.
- What it draws and plays may be given out, and its licence says so.

There is no fixed list of what a mod may do. If something is a problem, we say so when we look at it.

## What the tool checks

For each version, before we look at it:

- The zip has the size and the SHA-256 that `index.json` names.
- The zip is laid out as ModKit's packer does it, and its `mod.json` says the same as `index.json`.
- The checker (`modkit-check`) flies it with a made-up quad on two fields with three pilots. Each
  of the six flights must end with `RESULT OK`.
- Whether GitHub says that our release workflow made this zip (an attestation). The catalog has
  the answer in `"attested"`. For that, name one of our tags in your `release.yml`.

An approval is for one file, by its SHA-256. If the zip behind a version changes afterwards, it is
refused, by this tool and by the Companion.

## Approved does not mean safe

- We looked at the mod. We may not have flown it.
- A mod cannot see trees, wires or people. Fly where it is safe and allowed.
- On the goggles a mod has no files, no network and no settings of the goggles. One that goes
  wrong is stopped, and the live picture stays.

## For those who keep the catalog

### The list

```json
[
  { "repo": "you/your-mod", "level": "listed",
    "approved": {
      "1.1.0": "<the zip's SHA-256, 64 hex digits>",
      "1.0.0": "<the zip's SHA-256, 64 hex digits>"
    } }
]
```

| Key | What it says |
|---|---|
| `repo` | The GitHub repository |
| `level` | `official` for our own mods, `listed` for everybody else's |
| `approved` | The versions we approved, each with its zip's SHA-256. Only these are offered |
| `withdrawn` | Versions taken back, or `"all"` |

A mod with no approved version is not in the catalog.

### Approve a version

From the Companion's folder, with `kestrel-gnd` beside it:

```
cmake -S ../kestrel-gnd/modkit -B ../kestrel-gnd/build/modkit && cmake --build ../kestrel-gnd/build/modkit
node ../kestrel-gnd/modkit/tools/catalog.mjs --list tools/mods-list.json --out mods/catalog.json --check-cmd ../kestrel-gnd/build/modkit/modkit-check
```

1. Run it. For each new version it says `WAITS FOR APPROVAL` and prints the mod's line with that
   version in it.
2. Look at the mod: what changed, its files, and how it plays.
3. Put the printed line in `tools/mods-list.json` in the place of the old one.
4. Run it again. The version is now in `mods/catalog.json`.

`--look` only looks and writes no catalog. `--waiting page.md` also writes what waits as a page, with links
to what changed. A version that would fail is named too, with the reason and without a line to put in.

To have `"attested"` right, `gh` must be signed in and `MODKIT_KITS` must have the commits of
ModKit's tags, newest first, with spaces between (`git ls-remote --tags
https://github.com/gehee/fpvOS_modkit`; of a tag that is there twice, the line that ends with
`^{}`).

### Take a version or a mod back

```json
{ "repo": "you/your-mod", "level": "listed", "approved": { "1.0.0": "..." }, "withdrawn": ["1.1.0"] }
{ "repo": "you/your-mod", "level": "listed", "withdrawn": "all" }
```

The Companion then tells a pilot who has it. Taking the approval or the whole line out also stops the
offer, but tells nobody. An author can ask for this at any time: open an issue.

### On a timer

`modkit/workflows/catalog.yml` is for the day the catalog has a repository of its own. Its timer only
says what waits. A version is listed only when the list changes.

## Nothing is counted

The Companion reads one file. We do not count who reads it or what is put on, and a mod cannot
report anything.
