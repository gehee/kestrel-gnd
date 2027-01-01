# Your first mod

A game of your own, from nothing to flying it, in about half an hour. It is **Ring Rush**: thirty seconds,
as many rings as you can. You need no programming beyond copying, changing a number and seeing what it does.

You need: a computer with Linux or macOS (on Windows: WSL), `git`, CMake, a C++ compiler and Python 3. To fly it: a
Caddx Ascent VRX Pro with fpvOS, and a quad that AR already works with. Everything up to step 6 is done
without goggles.

## 1. Get the kit and build the checker

```
git clone https://github.com/gehee/fpvOS_modkit ~/fpvOS_modkit
KIT=~/fpvOS_modkit
cmake -S $KIT/modkit -B $KIT/build/modkit
cmake --build $KIT/build/modkit -j4
alias modkit-check=$KIT/build/modkit/modkit-check
```

The checker reads a mod as the goggles do, flies it with a made-up quad, and writes down what happened. You
will run it after every change. (`KIT` and the alias are for this terminal window: type those two lines again
in a new one.)

## 2. Copy the template and fly it

```
cp -r $KIT/modkit/templates/ar-game ~/ring-rush
cd ~/ring-rush
modkit-check .
```

The last line says `RESULT      OK`. Above it is the whole flight: when each gate was flown through, and every word the
pilot would have read.

## 3. How a game works

- You **bring models**: `assets.model("assets/ring.glb")`. The goggles have none of their own to give.
- You **add things**: `scene.add(ring_model, ...)`. The goggles find a free place ahead for it, draw it and watch it.
- You are **told what happened**: `mode.pass` is called when the quad flew through it.
- You **write words**: `hud.title` and `hud.sub`, in `mode.show`.

That is all there is.

## 4. Make it Ring Rush

First its ring. The kit has a small program that makes one, and you can change its numbers later:

```
cp $KIT/modkit/examples/ring-rush/src/make_ring.py src/
python3 src/make_ring.py assets/ring.glb
rm assets/gate.glb src/make_gate.py
```

(A model from Blender does as well: [`MODELS.md`](MODELS.md).) In the file is an object named `gate_1`: the opening. That
is how the goggles know when the quad flew through.

Then three files. Put these in place of what the template has.

`mod.json` says what the mod is. Your `id` must be one nobody else has.

```json
{
  "format": 1,
  "kind": "ar-game",
  "id": "ring-rush",
  "name": "RING RUSH",
  "version": "0.1.0",
  "author": "Your name",
  "licence": "MIT",
  "engine": "luau",
  "api": "2.0",
  "devices": ["soc:rk3568"],
  "plays": ["gps"],
  "card": { "help": "As many rings as you can in 30 seconds. The first ring starts the clock. It cannot see trees, wires or people." },
  "ready": "TAKE OFF: THE FIRST RING STARTS THE CLOCK",
  "how": ["FLY THROUGH THE RINGS, ONE AFTER THE OTHER.", "YOU HAVE 30 SECONDS."],
  "best": { "unit": "RINGS", "one": "RING" },
  "settings": [
    { "id": "ring_size", "name": "RING SIZE", "help": "How wide each ring is: 8, 6 or 4 m across.",
      "choices": ["LARGE", "MEDIUM", "SMALL"], "default": 1, "difficulty": true }
  ]
}
```

`main.luau` has the rules.

```lua
-- Ring Rush: as many rings as you can in 30 seconds. The first ring starts the clock.
local ring_model = assets.model("assets/ring.glb")     -- read at the top, before the flight

local mode = {}

local SECONDS = 30
local RADIUS = { 4, 3, 2 }   -- metres, for settings.ring_size 0, 1, 2 (a choice counts from 0, a list from 1)

local ring = nil             -- the ring that is up
local count = 0              -- rings flown through in this run
local ends = nil             -- time.now when the run is over; nil: the clock is not running
local last = nil             -- the last run's result

local function next_ring()
    ring = scene.add(ring_model, {
        place = { ahead = { 30, 60 } },
        size = RADIUS[settings.ring_size + 1] * ring_model.width,   -- its opening is 1 m in the file
        tint = hud.colors.next,
        target = true,
    })
end

-- Take-off, or the pilot starts over. Everything added before is gone.
function mode.start()
    count, ends, last = 0, nil, nil
    next_ring()
end

-- Each picture: is the time up?
function mode.update(dt)
    if ends and time.now >= ends then
        last, ends, count = count, nil, 0
        if best.submit(last) then            -- true: better than ever with this ring size
            hud.flash("NEW BEST " .. last, "good")
            sound.play("best")               -- the goggles' own sound
        else
            hud.flash("TIME IS UP", "good")
            sound.play("done")
        end
    end
end

-- It flew through the ring.
function mode.pass(thing)
    thing:remove()
    if not ends then ends = time.now + SECONDS end
    count += 1
    sound.play("ring")                       -- ours, from sounds.json
    next_ring()
end

-- Each picture, last: what the pilot reads.
function mode.show()
    if ends then
        hud.title(string.format("%d   %.0f S", count, ends - time.now))
        hud.bar((ends - time.now) / SECONDS)
    else
        hud.title(if last then "RINGS " .. last else "RING RUSH")
        hud.bar(nil)
    end
    hud.sub(if ring.up then string.format("RING %.0f M", ring.dist) else "NEXT RING COMING")
end

-- Landed: the result, on the screen for 15 s.
function mode.land()
    hud.title(if last then "RINGS " .. last else "NO RUN FINISHED")
    hud.sub(if best.value then "BEST " .. best.value else "THE CLOCK RUNS FOR 30 SECONDS")
end

return mode
```

`sounds.json` is new: one sound of the game's own, described and not recorded. The goggles make it.

```json
{
  "ring": { "volume": 0.6, "room": 0.2, "layers": [
    { "wave": "glass", "hz": 587, "notes": [0, 7], "decay": 0.6 },
    { "wave": "sine", "hz": [140, 60], "glide": 0.08, "decay": 0.2 }
  ] }
}
```

## 5. Check it

```
modkit-check .
```

Read the flight from the top:

```
      0.73  start                                  the quad took off
      5.11  pass #1 "1"                            the first thing, through its gate_1
      5.11  sound.play ring                        what your script did about it
     35.11  hud.flash NEW BEST 8                   the thirty seconds were over
RESULT      OK
```

(Your distances and times are others.) If something is wrong it says what, and in which line. Then try what a
pilot does and you did not think of:

```
modkit-check . --field area                 # in a play area the pilot has made
modkit-check . --pilot hover                # nobody flies through anything
modkit-check . --pilot away                 # the pilot flies out of the field
modkit-check . --set ring_size=LARGE        # the option at its first value,
modkit-check . --set ring_size=SMALL        # and at its last
modkit-check . --pictures shots             # pictures of it, in the folder shots
```

Every one must end with `RESULT      OK`.

**Five things that catch everybody once:**

| | |
|---|---|
| Read `settings` where you use it | At the top of the file it is still the default: what the pilot chose comes later |
| A choice counts from 0, a list from 1 | So it is `RADIUS[settings.ring_size + 1]` |
| Add your things in `mode.start` | What was added at the top of the file is gone at take-off |
| `thing:remove()` when you are done with it | It stays until you take it away |
| Use `time.now` for time | The number of pictures in a second is not fixed |

## 6. Fly it

Copy the folder `ring-rush` into `fpvos/mods` on the goggles' SD card (make the folders if they are not there), put the
card back and turn the goggles on. Or make a zip and put that on with the fpvOS Companion, on its Mods page:

```
node $KIT/modkit/tools/pack.mjs . --tag v0.1.0      # makes fpvos-mod.zip; needs Node.js
```

On the goggles press Up until the AR panel is open. RING RUSH is a card after the games that came with the
goggles; OK chooses it, OK again opens its page with RING SIZE. **It cannot see trees, wires or people**: fly it first
where you know there are none, with a spotter.

If the goggles say something about it, the mod's line in the panel's MODS list has the reason.

## 7. Change something

Change one thing, run the checker, fly it:

- `SECONDS = 60`.
- `place = { ahead = { 60, 100 } }`: farther apart, so faster.
- Another look: `THICK = 0.3` in `src/make_ring.py`, and make the ring again.
- A ring that does not wait: take it away when it has been up for 8 seconds. [`examples/ten-rings/`](examples/ten-rings/) does that.
- Something else than rings: models with animations, crowds, things that can be hit or shot at. It is all in
  [`templates/ar-game/AGENTS.md`](templates/ar-game/AGENTS.md) and [`MODELS.md`](MODELS.md).

**With an assistant** (Claude and the like): open your mod's folder and say what you want the game to be.
`AGENTS.md` came with the template and tells the assistant everything there is, and the assistant can run the checker itself.

## 8. Give it to others

Raise `"version"` with every change you give out. Write in `README.md` how it is played, and make a
picture: `cover.jpg`, 1280 x 720 (one of the checker's will do: `sips -s format jpeg -z 720 1280 shots/ring-rush-003.png --out cover.jpg`
on a Mac, `ffmpeg -i shots/ring-rush-003.png -s 1280x720 cover.jpg` elsewhere). Then push the folder to a public
GitHub repository. A pilot who has its address can already put it on: the Companion says that we have not looked at it.

**Add the topic `fpvos-mod` to the repository**, so that pilots find it: on its GitHub page, the gear next to *About*, then
*Topics*. Or `gh repo edit --add-topic fpvos-mod`. All the mods that have it: <https://github.com/topics/fpvos-mod>.

Releases, updates and the catalog: [`GUIDE.md`](GUIDE.md).
