# Writing an AR game for fpvOS (fpvOS ModKit 2)

This folder is a mod: a game drawn over the live FPV picture on fpvOS goggles. A pilot flies a real quad; the
mod puts its own models into the air and decides the rules. Everything a mod can use is on this page. If it is
not here, it does not exist: do not guess a name, check with `modkit-check`. (More on models, animations and
shaders: `MODELS.md` in the kit. The package, covers and releases: `MOD.md`.)

| File | What it is |
|---|---|
| `mod.json` | What the mod is: its name, who made it, where it runs, its options |
| `main.luau` | Its rules, in [Luau](https://luau.org) (Lua with types). It ends with `return mode` |
| `assets/` | Its models (`.glb`) and pictures (`.png`, `.jpg`). The goggles have none to give: bring your own |
| `sounds.json`, `sounds/` | Its own sounds, if it brings any |

Other `.luau` files beside `main.luau` are loaded with `require("name")`.

```lua
local gate_model = assets.model("assets/gate.glb")     -- models are read here, at the top
local mode = {}
local score = 0

local function next_gate()
    scene.add(gate_model, { place = { ahead = { 40, 80 } }, size = 7, target = true })
end

function mode.start()                      -- the quad took off
    score = 0
    next_gate()
end

function mode.pass(thing, how)             -- it flew through the gate
    thing:remove()
    score += 1
    hud.flash("+1", "good")
    next_gate()
end

function mode.show()                       -- each picture: what the pilot reads
    hud.title("SCORE " .. score)
end

return mode
```

## What is yours to decide, and what is not

- **Where things are is yours.** The goggles hold nothing back: not near the ground, not outside the field, not in the
  middle of the view. We look at that when we approve a version for the catalog. `field.allowed` puts a place
  where the pilot may fly.
- A mod **cannot see** trees, wires, buildings or people. Never lead the pilot low, near people, or to a place on the
  ground. End `card.help` with "It cannot see trees, wires or people."
- The HUD and its warnings are always on top. When the quad is too far out the goggles say so on the second line.
- The pilot takes your things away, and back, by holding the button (USER1) for 2 s; 5 s where the mod has claimed it.
- The script runs in a closed box: no files, no network, no setting of the goggles. One with an error, or that does not
  answer for half a second, is ended: `MOD STOPPED`, and the plain picture stays.

## Places and units

Metres, seconds, degrees. A place is a vector: **x east, y north, z up**. `vector.create(x, y, z)`, `v.x`,
`vector.magnitude(v)`, `vector.normalize(v)`, `vector.dot(a, b)`. Headings: 0 north, 90 east. All places are counted
from one point, and it stays the same from flight to flight; `field.home` is where this flight took off.

## Events: functions in the table you return, all optional

A name that is not in this list is an error, so a typing mistake is found at once.

| Function | When |
|---|---|
| `mode.start()` | Take-off, and each time the run starts over. The scene is empty: add your things here |
| `mode.update(dt)` | Each picture, first. The number of pictures in a second is not fixed: use `dt` or `time.now` |
| `mode.placed(thing)` | A thing that had to wait for its place has it now |
| `mode.pass(thing, how)` | Flown through: [below](#flown-through-flown-into) |
| `mode.hit(thing, how)` | Flown into |
| `mode.show()` | Each picture, last: set the words here |
| `mode.land()` | Landed. Set `hud.title` and `hud.sub` to the result: they stay for 15 s |
| `mode.ground(dt)` | Each picture on the ground, before and after the flight. With it your things are drawn there too; `drone.flying` is false. The scene is emptied before `start` and after `land`: put it up when `scene.count() == 0` |
| `mode.restart()` | The pilot pressed Down: from the start again. `mode.start()` ran just before |
| `mode.again()` | The pilot's button asked for everything somewhere else. `mode.start()` ran just before |
| `mode.field_changed()` | The play area is another, or gone, or `field.place` is known now. `field` is already new |
| `mode.settings_changed()` | The pilot changed an option. Never while armed |
| `mode.content_changed(id)` | Another of the pilot's maps is on, or none. Never in flight |
| `mode.gate(n)`, `mode.lap(lap)`, `mode.lap_start(first)` | The pilot's course: [below](#course-the-pilots-own-courses) |
| `mode.trick(t)` | A trick was read (`"uses": ["tricks"]`, and an air unit that sends its motion): `t.kind`, `t.name`, `t.turns`, `t.dir` (1 or -1), `t.secs`, `t.points`. Kinds: `flip`, `roll`, `yaw_spin`, `inverted_yaw_spin`, `power_loop`, `barrel_roll`, `trippy_spin`, `split_s`, `half_matty`, `immelmann`, `orbit`, `side_flip` |

## `assets`: read at the top of the script, never in a function

```lua
local dragon = assets.model("assets/dragon.glb")       -- glTF 2.0, one file (Blender: glTF Binary)
local card = assets.picture("assets/card.png")         -- a picture as an upright card
print(dragon.length, dragon.width, dragon.height)      -- metres, as in its file; also .triangles
for _, name in dragon.clips do print(name) end         -- its animations
```

Also `assets.shader({ ... })`, a look of your own, and `assets.mesh(corners, faces)`, a shape made by the script,
in flight too: `MODELS.md`.

## `scene`: your things

```lua
local thing = scene.add(model, { place = { ahead = { 40, 80 } }, size = 6 })
scene.remove(thing)              -- or thing:remove()
scene.clear()                    -- all of them
local n = scene.count()          -- how many there are
```

`place` is needed, one of two:

- `{ ahead = { 40, 80 } }`: the goggles find a free place so far from the quad, in the field, where it is going. If there is
  none now they go on trying; until then `thing.up` is false and `thing.pos` nil. Also `spread` (degrees to each side,
  70), `clear_of_home`, `clear_of_me` (metres, 15), `turn` (how far it may face away, 25), `up` (metres higher or lower, 6).
  In a room it is close, whatever you ask.
- `{ at = vector.create(x, y, z), facing = 90 }`: exactly there.

| Option; can be read and set later | |
|---|---|
| `size` | Its longest side in metres. Left out: as in the file |
| `facing`, `pitch`, `roll` | Degrees |
| `alpha`, `tint` | 0 to 1; `vector.create(r, g, b)`: 1 leaves a colour as it is, 4 is the most |
| `target` | `true`: something to fly to. The first one gets an arrow. `"dot"`: on the map, with no arrow |
| `through`, `margin`, `solid` | [Flown through, flown into](#flown-through-flown-into) |
| `faces_you` | `true`: it always turns to the pilot |
| `in_view` | `true`: its place is the camera's: x to the right, y ahead, z up. It stays with the picture |
| `rises` | `true`, or `"edges"` with its lines alight: it comes up behind a front, `scene.front({ from = place, way = V(1, 0, 0), speed = 15 })` |
| `label`, `label_tint`, `label_size`, `label_alpha` | Words over it, 31 letters; a colour, each 0 to 1; 12 to 90; 0 to 1. On 24 things at once |
| `material`, `values` | A shader of yours, and its numbers |

| Of a thing | |
|---|---|
| `pos` | Where it is. Set it in `mode.update` to move it: the goggles draw it smoothly in between |
| `up`, `gone` | It has its place; it was removed |
| `middle`, `dist` | The model's middle; metres from the quad to `pos` |
| `forward`, `right`, `above` | Which way it points, vectors |
| `data` | A table of your own |
| `look_at(place)`, `remove()` | |
| `play(name, { loop = true })`, `stop()`, `playing` | Its animations. Also `speed`, `from` |

`scene.many(model, count, options)` is a crowd, up to 2000 copies drawn in one go: `crowd:put(i, pos, facing, size)`,
`crowd:paint(i, tint, alpha)`, `crowd:hide(i)`. They are for looking at: not flown through, hit or a target. `MODELS.md`.

### Flown through, flown into

```lua
scene.add(ring, { place = place, through = 3 })          -- a round opening, radius 3 m, about its middle, the way it faces
scene.add(gate, { place = place, through = { 4, 3 } })   -- 4 m wide, 3 m tall
scene.add(rock, { place = place, solid = true })         -- its own shape is solid. A number: a ball of that radius
```

- Better: put it into the model. An object named `gate_...` in the `.glb` is an opening and one named `hit_...` is
  what is solid. They are not drawn, and grow with `size`.
- `solid = false`: nothing is. Left out: solid if the file has `hit_` objects.
- `margin`: so far past an opening's edge still counts. Left out: 1.5 m, 0.25 in a room.
- `mode.pass(thing, how)`: `how.part` (the name after `gate_`, `""` for `through`), `how.pos`, `how.front` (from the side it
  faces), `how.off` (metres from the middle). The same opening is told once in half a second.
- `mode.hit(thing, how)`: `how.part`, `how.pos`. Once for each touch. The quad counts as 0.15 m.
- Both come after `mode.update` of the same picture.

### The line of fire, and what is near

```lua
local thing, place, dist, part = scene.ray(drone.pos, drone.forward, 300)   -- the first thing on it, or nil
local list, dists = scene.near(drone.pos, 30)                               -- within 30 m, the nearest first
```

`scene.ray` meets a thing's shape, its `hit_` parts or its ball, but none with `solid = false`. A fourth value is a
thing to leave out.

## What a mod reads: new in each picture, never to be set

While the script is read there is no flight yet: only `settings` (at the defaults), `saved` and `kestrel` are there.

| | |
|---|---|
| `drone.pos`, `drone.vel` | Where the quad is; its velocity |
| `drone.forward` | Where the camera looks |
| `drone.nose`, `drone.right`, `drone.up` | How the quad itself is turned, vectors |
| `drone.pitch`, `drone.roll`, `drone.turn_rate` | Degrees; degrees a second |
| `drone.angle_mode` | `true` while Betaflight holds the quad level by itself: it cannot flip or roll then |
| `drone.speed`, `drone.ground_speed`, `drone.pace` | m/s; `pace` is the ground speed eased over 3 s |
| `drone.height`, `drone.climb` | Metres over the take-off; m/s up |
| `drone.heading`, `drone.course` | Degrees: where it points; where it is going |
| `drone.flying` | false on the ground |
| `field.home` | Where this flight took off |
| `field.indoor` | Flying in a room, without GPS: make everything small and close |
| `field.bounded`, `field.area` | The pilot has a play area; its corners in order (a room of known size has four). nil: none |
| `field.radius`, `field.floor`, `field.top` | Metres: how far out, how low and how high the pilot may fly |
| `field.far`, `field.no_room` | The quad is too far out; there was no room for what you asked |
| `field.place`, `field.place_at` | A number for this field, the same each time the pilot takes off here; where that place is now. nil until known |
| `time.now`, `time.dt`, `time.run` | Seconds: a clock; the last picture's length; since this run started |
| `settings.<id>` | What the pilot chose: [Options](#options) |
| `best.value` | The best result so far, or nil. From `mode.start` on |
| `kestrel.api`, `kestrel.device`, `kestrel.soc` | `"2.0"`, `"caddx-ascent-vrx-pro"`, `"rk3568"` |
| `kestrel.limits` | `.things`, `.copies`, `.triangles`, `.memory_kb` |
| `kestrel.has("tricks")` | Whether these goggles have a feature |

```lua
local free = field.inside(place, 3)      -- room for something 3 m to each side: in the field, the play area or the room
local over = field.ground(place)         -- metres the ground there is known to be over the take-off, else 0
local good = field.allowed(place, 3)     -- the place, moved up or down to where something of that radius may be; nil: outside
```

These three ask the goggles: fine for some places in a picture, not for hundreds.

## `view`: the camera

```lua
local at = view.at(0.5, 0.9, 1)          -- for a thing with in_view: 1 m ahead, through that place of the picture
local way = view.way(0.5, 0.5)           -- the way that place of the picture looks, in the world
local seen, x, y = view.sees(place)      -- is a place in the picture, and where
```

In the picture 0, 0 is the upper left and 1, 1 the lower right.

## `hud`: what the pilot reads

Short, plain, capitals. The font has A-Z, 0-9 and common signs.

```lua
hud.title("SCORE 12")                    -- the large line, 47 characters at most
hud.sub("3 IN A ROW   GATE 52 M")        -- the line under it, 95 at most
hud.sub("RUN OVER", "important")         -- also shown while the goggles have a warning of their own; "warn": in amber
hud.bar(0.4)                             -- a bar, 0 to 1;  hud.bar(nil): none
hud.flash("+5", "good", 2)               -- large, for so many seconds (1.5). "good" or "bad"
hud.streaks(1)                           -- streaks of light past the pilot; how fast, up to 4
hud.ready("LEVEL 3", "FIVE GATES")       -- before take-off, in place of the name and "ready" of mod.json
hud.offer("level", 417)                  -- a number option's line on the game's page then offers this value
```

`hud.colors.next`, `.after`, `.quiet`, `.text`, `.warn` and `.dark` are the colours of the pilot's theme, vectors for `tint`. Read
them as you use them: the pilot may change the theme.

## `best` and `saved`: what is kept

```lua
local better = best.submit(42)           -- a result; true: a new best. Shown on the game's card
best.submit(42, "hard")                  -- one of several, by name;  best.of("hard");  best.show("hard"): the one shown
best.words("NO. 417 IN 45.2 S")          -- the card says this in place of the figure;  best.clear(): no best any more
```

`saved` is a table of yours that is there again the next time: numbers, texts, true and false, vectors, and tables of
them, 256 KB. Change it at any time; it is written after landing.

```lua
function mode.start()
    saved.flights = (saved.flights or 0) + 1
end
```

Something kept for one field: `saved[tostring(field.place)] = { ... }`, with its places as `pos - field.place_at`.

## `rng`

`rng.unit()` (0 to 1), `rng.range(a, b)`, `rng.int(a, b)`, `rng.shuffle(list)` (mixes the list itself), `rng.seed(417)` (the
same numbers from here on, every time). `math.random` does not exist.

Of Luau's own there are `math`, `string`, `table`, `vector`, `bit32`, `buffer`, `utf8`, and `print` for the checker's list. There is no `os`,
`io`, `debug`, `coroutine` or `loadstring`.

## `button`: the pilot's button (USER1 in Betaflight)

```lua
button.claim(true)                       -- it is the mod's: no press calls mode.again.  false: given back
if button.down then fire() end           -- it is held
if button.missing then hud.ready("SET UP USER1", "IN BETAFLIGHT") end   -- there is none
```

It is seen about 0.1 s late: good for a shot or a jump, not for timing.

## `sound`

```lua
sound.play("pass", { volume = 0.6, pan = -0.5, pitch = 3 })   -- 0 to 1; -1 left to 1 right; semitones, -24 to 24
local engine = sound.play("engine", { loop = true, volume = 0.3 })
engine.pitch = drone.speed / 4           -- volume, pan and pitch can change while it plays
engine:stop(0.5)                         -- dies away over half a second
```

Play a sound as a thing happens, not in every picture. 24 are heard at once. What goes round ends on landing. They come out of the
screen, over HDMI; the pilot sets how loud, and a battery alarm silences them. Never let the game depend on them.

**The goggles' own:** `shot`, `hit`, `count`, `pass`, `point`, `bonus`, `aimed`, `wave`, `down`, `go`, `lap`, `miss`, `hurt`, `crash`, `done`, `best`, `over`. Bring one of
the same name and yours is played.

**Your own:** `sounds/hit.wav` is the sound `"hit"`. `sounds.json` has recipes the goggles make a sound from, and settings for files:

```json
{
  "pass": { "volume": 0.6, "room": 0.3, "layers": [
    { "wave": "noise", "level": 0.5, "swell": true, "attack": 0.08, "decay": 0.4, "filter": "band", "cutoff": [900, 3600] },
    { "wave": "glass", "level": 0.5, "at": 0.07, "hz": 587, "notes": [0, 7], "decay": 0.9 }
  ] },
  "engine": { "loop": true, "seconds": 2, "layers": [ { "wave": "saw", "hz": 110, "filter": "low", "cutoff": 900 } ] }
}
```

| In a layer (1 to 12 of them) | |
|---|---|
| `wave` | `sine`, `triangle`, `saw`, `square`, `noise`, `bell`, `glass` |
| `level`, `pan`, `at` | 0 to 1; -1 to 1; seconds into the sound that it begins |
| `attack`, `hold`, `decay`, `swell` | Seconds; `"swell": true` comes up as a sound played backwards does |
| `hz`, `glide`, `notes` | The pitch, or `[from, to]` and the seconds that takes; a chord in semitones |
| `voices`, `detune`, `width` | Up to 7 of it, cents apart, how far to the sides |
| `filter`, `cutoff`, `sweep`, `q` | `low`, `high`, `band`; Hz or `[from, to]`; seconds; 0.5 to 12 |
| `drive`, `fm`, `fm_ratio`, `fm_decay` | Grit, 0 to 1; metal, 0 to 12 |
| `vibrato`, `vibrato_hz`, `tremolo`, `tremolo_hz` | Pitch and loudness moving |

For the whole sound: `volume`, `room`, `room_seconds`, `room_tone`, `echo`, `echo_seconds`, `punch`, `loop`, `seconds` (8 at the most). A loop named
`"bed"` plays by itself while flying. `sound.make("laser", { layers = { ... } })` makes one from the script, at its top.

## `course`: the pilot's own courses

With `"uses": ["courses"]` the pilot's race course is yours to play on: they build it, the goggles time it, **your mod
draws it**.

```lua
local ring = assets.model("assets/ring.glb")
local mode = {}
function mode.start()
    for i, g in course.places do                       -- every gate: pos, facing, size (metres across)
        scene.add(ring, { place = { at = g.pos, facing = g.facing }, size = g.size, target = i == course.next })
    end
end
function mode.gate(n) sound.play("pass") end           -- through gate n (not at a lap's start or end)
function mode.lap_start(first) if first then sound.play("go") end end
function mode.lap(lap)                                 -- lap.time; lap.best: the best now; lap.before: the best before it, or nil
    hud.flash(string.format("LAP %.2f", lap.time), if lap.best then "good" else "bad", 3)
end
return mode
```

`course.name`, `.gates`, `.places`, `.recording` (the pilot is putting gates up now: `places` has those so far), `.next`, `.dist`, `.in_lap`, `.lap`, `.time`,
`.laps`, `.last`, `.best`, `.delta` (seconds against the best lap). What does not apply is nil. `course.ghost(true)`, `course.rabbit(3)` (percent
faster) and `course.lines(3)` draw the goggles' own best lap, a faster one and the last flights. The goggles' race panel
is shown unless the script sets `hud.title`. `course.own(true)`: the script flies a course of its own and times it: no laps on the pilot's, the map shows
the script's targets and USER1 records nothing, until `course.own(false)`. Goggles from before it have no `course.own`: look first. Give the pilot the page of their courses: `{ "id": "courses", "name": "Courses", "kind": "page" }` in `settings`.

## `content`: the pilot's own maps

Say in `mod.json` what can be placed. The Map Editor in the fpvOS Companion then offers it, and the script gets the map.

```json
"content": [
  { "id": "arenas", "name": "ARENA", "kind": "map", "most": 20,
    "fields": [ { "id": "waves", "name": "WAVES", "kind": "number", "from": 1, "to": 10, "default": 3 } ],
    "items": [
      { "id": "turret", "name": "TURRET", "shape": "point", "least": 1, "most": 30, "height": [3, 40], "turns": true },
      { "id": "ring", "name": "RING", "shape": "gate", "size": [4, 10] },
      { "id": "patrol", "name": "PATROL", "shape": "path" },
      { "id": "safe", "name": "SAFE ZONE", "shape": "zone", "size": [5, 60] } ] }
]
```

```lua
function mode.start()
    local map = content.arenas                         -- nil: the pilot chose none
    if not map then return play_without() end
    for i, t in map.turret do put_turret(t.pos, t.facing) end
end
```

| `shape` | The script gets |
|---|---|
| `"point"` | `pos`, and `facing` if `turns` |
| `"gate"` | `pos`, `facing`, `size` (metres across), in order |
| `"path"` | `points`: a list of places, 32 at most |
| `"zone"` | `pos` (on the ground), `radius`, `bottom`, `top` |

A map has its `name`, its fields, and a list for each item. Its places are like all others. 8 maps, 12 items and 12 fields at the most;
a field is a `number`, `choice`, `switch` or `text`. Play without a map too; a game that cannot has `"uses": ["content"]`.
Read `content` in `mode.start`: it is given anew just before.

## `mod.json`

```json
{
  "format": 1,
  "kind": "ar-game",
  "id": "my-mod",
  "name": "MY MOD",
  "version": "1.0.0",
  "author": "Your name",
  "licence": "MIT",
  "engine": "luau",
  "api": "2.0",
  "devices": ["soc:rk3568"],
  "plays": ["gps"],
  "card": { "help": "One or two sentences on how it is played. It cannot see trees, wires or people." },
  "ready": "TAKE OFF: THE FIRST GATE COMES UP AHEAD",
  "how": ["A SHORT LINE ON HOW IT IS PLAYED.", "ANOTHER."],
  "best": { "unit": "POINTS", "one": "POINT" }
}
```

| Key | |
|---|---|
| `id` | 2 to 32 of `a-z 0-9 -`. Yours alone: it is how the goggles tell mods apart |
| `name` | On the HUD, capitals, 24 at most |
| `version` | Three numbers. Raise it with every change you give out |
| `engine`, `api` | `"luau"`, `"2.0"` |
| `devices` | Needed. Where it may run: `"soc:rk3568"`, or a receiver by name, `"caddx-ascent-vrx-pro"`. The others refuse it |
| `plays` | `"gps"`, `"vision"` (outdoors without GPS), `"indoor"` (a room). List a room only if it is fun with things 3 to 5 m away |
| `play_area` | `"optional"`, `"required"` or `"none"`: whether it is meant for a play area. For the reader |
| `card.help`, `ready`, `how` | For the pilot: 400 characters; the line before take-off, 95; up to 6 lines, 95 each |
| `best` | `{ "unit": "POINTS", "one": "POINT" }`, or `{ "kind": "time" }` (lower is better). `"higher_is_better": false` turns a number round |
| `uses` | What it cannot do without: `tricks`, `sound`, `button`, `courses`, `content`. Goggles without it say NEEDS A NEWER fpvOS |
| `settings`, `content` | The pilot's options; what they can place on a map |

## Options

Up to 8, listed in `mod.json`. You write no menu: the goggles and the Companion draw them and keep what was chosen.

```json
"settings": [
  { "id": "gate_size", "name": "GATE SIZE", "help": "How wide each gate is: 8, 6 or 4 m across.",
    "choices": ["LARGE", "MEDIUM", "SMALL"], "default": 1, "difficulty": true },
  { "id": "moving", "name": "MOVING GATES", "help": "ON: a gate left for 20 s moves somewhere else.",
    "kind": "switch", "default": true },
  { "id": "distance", "name": "DISTANCE", "help": "How far ahead the next gate comes up.",
    "kind": "number", "from": 20, "to": 60, "step": 10, "unit": "M", "default": 30 }
]
```

| Kind | `settings.<id>` |
|---|---|
| A choice: 2 to 8 words of 12 letters | The word's number **from 0**; a Luau list counts from 1: `RADIUS[settings.gate_size + 1]` |
| `"switch"` | `true` or `false` |
| `"number"`: `from`, `to`, and if wanted `step`, `unit`, `zero` (the word for 0) | The number |

- `id`: 2 to 16 of `a-z 0-9 _`. `name`: 20 at most. `help`: 120 at most.
- Read `settings` where you use it, not once at the top: there it is still the default.
- `"difficulty": true`: each of its values keeps a best of its own; `best` always works on the values chosen now.
- `"when": { "moving": [true] }`: shown only while an option before it has one of these values.
- Never make an option that leads the pilot low, or for the play area or the height limit: those are the goggles'.

## Limits

| | |
|---|---|
| The mod | 32 MB as a zip, 64 MB unpacked, 400 files. It is read from the SD card. As a folder: 16 MB |
| Things, copies | 1000; 2000 in all crowds |
| Drawn in one picture | 30,000 triangles and 150 pieces. Over that the farthest are left out, and the checker says so |
| Models and pictures | 64 MB on the graphics chip; a texture 1024 x 1024 |
| The script | 64 MB of memory; a `.luau` 256 KB, all of them 1 MB. An answer later than 4 ms is used a picture later |
| Sounds | 32; a `.wav` 1 MB and 10 s (a loop 30 s) |
| Bests | 64, counting each name and each value of a `difficulty` option |

## Check it

Run the checker after every change, and read all it prints. It is built once, from the ModKit repository:

```
KIT=~/fpvOS_modkit                              # where you put the ModKit repository
cmake -S $KIT/modkit -B $KIT/build/modkit && cmake --build $KIT/build/modkit -j4
alias modkit-check=$KIT/build/modkit/modkit-check
```

```
modkit-check .                                  # read it, then fly it for 60 s
modkit-check . --field area                     # in a play area;  --field room: a room without GPS
modkit-check . --pilot hover                    # what happens when nothing is flown through?
modkit-check . --pilot away                     # it flies out of the field;  --pilot wander: ignores the mod
modkit-check . --set gate_size=SMALL            # with an option at another value
modkit-check . --seed 7 --fly 120               # other numbers, a longer flight
modkit-check . --place 2 --angle-mode            # at a field with a number (field.place), in Angle mode
modkit-check . --map my-map.json                # on a map the Companion's Map Editor exported
modkit-check . --saved kept                     # twice: is what was saved there again?
modkit-check . --pictures shots                 # what the pilot sees, every 5 s (--every 1: each second)
modkit-check . --sounds out                     # each of its sounds as a .wav
```

It ends with `RESULT      OK`, or what is wrong with the file and the line. A mod is ready when it does so for every field in `plays`, with
the pilots `targets`, `hover` and `away`, and with each option at its first and its last value. Then look at the pictures: is
it clear what to do, and can the pilot still see where to fly?

The checker's pilot flies to things with `target`, and holds a claimed button for one second in four. It flies no tricks and
never presses Down. Shaders are only read there: they are built on the goggles.

## Give it out

The folder is a git repository, `mod.json` at its top, public on GitHub. Try it from the folder `fpvos/mods` on the SD card,
or with the fpvOS Companion, page Mods. To release it, set `"version"`, commit, and push the tag of the same number: `git tag v1.0.0 && git push origin v1.0.0`. The workflow that came with
the template checks and packs it. Give it a `cover.jpg`, 1280 x 720, and a `README.md` for the pilot.

Add the topic `fpvos-mod` to the repository on GitHub, so that pilots find it (`gh repo edit --add-topic fpvos-mod`). A
repository made from the template does not have it by itself.

Never put a recording of a real flight, a place or a name in a mod.

## Style

Professional, like a big-budget game: no jokes on the HUD, nothing cartoonish. Never ask the pilot to look away from flying to read
a long line.
