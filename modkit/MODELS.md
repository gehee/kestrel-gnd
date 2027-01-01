# Your own models in the world

A mod brings its own models and pictures, and puts them into the world. The goggles draw them on the
graphics chip over the live video. They have no models to lend: what the pilot sees in the air is yours. Whole examples:
[`examples/ring-rush/`](examples/ring-rush/) (a ring), [`examples/balloons/`](examples/balloons/), and
[`examples/dragon/`](examples/dragon/) with an animation, a shader, a crowd and a shape made in flight.

```lua
local dragon = assets.model("assets/dragon.glb")     -- at the top of the script, outside of functions
local mode = {}
local d

function mode.start()
    d = scene.add(dragon, { place = { ahead = { 40, 80 } }, size = 6, target = true })
end

function mode.update(dt)
    if d.up then d.facing += 30 * dt end             -- d.up: it has found its place
    if d.up and vector.magnitude(d.middle - drone.pos) < 3 then
        hud.flash("CAUGHT")
        d:remove()
        mode.start()
    end
end

return mode
```

The rest (`hud`, `sound`, `best`, `saved`, options, the pilot's courses and maps) is on
[the AR game's page](templates/ar-game/AGENTS.md).

## Files

| | |
|---|---|
| `assets.model("assets/x.glb")` | A glTF 2.0 file in one piece (Blender: Export > glTF 2.0, format glTF Binary). Colours, textures, vertex colours, cut-out and see-through materials are used |
| `assets.picture("assets/x.png")` | A picture (`.png`, `.jpg`) as an upright card |
| `assets.shader({ ... })` | A look of your own: [Shaders](#shaders) |
| `assets.mesh(corners, faces)` | A shape made by the script, also in flight: [Shapes](#shapes-made-by-the-script) |

- Files are read, and shaders made, while the script is read, before the flight. In a function they are an error.
- **Not read:** shape keys, and files packed with Draco or meshopt. The checker says so.
- A model stands as in its file: up is up, and its front is the front of glTF (+Z; in Blender, -Y).
- `model.length`, `.width`, `.height` are metres in its file, `.triangles` how many it has,
  `.clips` the names of its animations.

## Things

`scene.add(model, options)` gives a thing.

| Option | |
|---|---|
| `place` | Needed. `{ ahead = { 40, 80 } }`: the goggles find a free place so far ahead (also `spread`, `clear_of_home`, `clear_of_me`, `turn`, `up`). Or `{ at = vector.create(x, y, z), facing = 90 }`: exactly there |
| `size` | Its longest side in metres. Left out: as in the file |
| `target` | `true`: something to fly to; the first one gets an arrow. `"dot"`: on the map, with no arrow |
| `through`, `margin`, `solid` | [Openings, and what is solid](#openings-and-what-is-solid) |
| `in_view` | `true`: its place is the camera's, x to the right, y ahead, z up: a cockpit, a gun |
| `label`, `label_tint`, `label_size`, `label_alpha` | Words over it, 31 letters |
| `faces_you` | `true`: it always turns to the pilot (for cards) |
| `rises` | `true` or `"edges"`: it comes up behind [a front](#a-world-that-comes-up) |
| `facing`, `pitch`, `roll` | Degrees; facing 0 is north, 90 east |
| `alpha`, `tint` | 0 to 1; and `vector.create(r, g, b)`, 1 leaves a colour as it is |
| `material`, `values` | A shader of yours, and its numbers |

All but `place` can be read and set later, and `thing.pos` too: to move something, set its `pos` in
`mode.update`. The goggles draw it smoothly in between.

| Only to read, or to call | |
|---|---|
| `up` | It has its place. Until then `pos` and `middle` are `nil` |
| `middle`, `dist` | The middle of the model, and how far the quad is from `pos` |
| `forward`, `right`, `above` | Which way it points, as vectors |
| `gone` | It was removed |
| `data` | A table of your own |
| `look_at(place)`, `remove()` | |
| `play(name)`, `stop()`, `playing` | [Animations](#animations) |

`scene.clear()` takes all of them away, `scene.count()` says how many there are. A new flight begins with none.
`mode.placed(thing)` is called when a thing that had to wait has found its place.

## Openings, and what is solid

Say in the model where a quad flies through and what it can hit. In Blender, name an object:

- `gate_...`: an opening. A flat face does, or a closed shape: then into it counts. `mode.pass(thing, how)` is called.
- `hit_...`: what is solid, in a few flat sides. `mode.hit(thing, how)` is called.

They are not drawn, and turn, move and grow with the thing. `how.part` is what comes after the `_`. A model may have 64 of
them, with 4000 triangles in all. Without them a script can say it: `through = 3` (a round opening of that radius),
`through = { 4, 3 }`, `solid = true` (the shape itself) or `solid = 2` (a ball).

```lua
local ring = assets.model("assets/ring.glb")           -- it has an object named gate_1
local mode = {}
function mode.start() scene.add(ring, { place = { ahead = { 30, 60 } }, size = 7, target = true }) end
function mode.pass(thing, how)
    hud.flash(if how.off < 1 then "RIGHT THROUGH THE MIDDLE" else "THROUGH")
    thing:remove()
    mode.start()
end
return mode
```

No Blender? [`templates/ar-game/src/make_gate.py`](templates/ar-game/src/make_gate.py) makes a gate from a few numbers, with Python alone.

## Animations

What was animated in Blender with bones, or by moving objects, plays on the graphics chip.

```lua
beast:play("fly", { loop = true })                     -- also speed = 1.5, from = 0.4 (seconds into it)
if not beast.playing then beast:play("glide") end      -- playing: the name of what it plays, nil when it is over
```

- Without `loop` it plays once and stays at its end. `stop()` puts the model back as it stands in its file.
- In Blender's export, leave **Animation** on. Each action is one animation, under its name.
- A model may have 64 bones, 32 animations, and 34 seconds of them in all. Every corner hangs on 4 bones at most.

## Many at once

A flock, sparks, a forest: `scene.many(model, count, options)` puts up to 2000 copies of one model into the
world. They are drawn in one go, so 1000 copies cost about as much of the processor as one thing.

```lua
local birds = scene.many(bird, 200, { size = 0.5 })
birds:put(i, pos, facing, size, pitch, roll)           -- number i is there now; all but pos may be left out
birds:paint(i, vector.create(1, 0.5, 0), 0.8)          -- its colour, and how much it covers
birds:hide(i)                                          -- until it is put again
birds:play("flap", { loop = true, apart = true })      -- apart: not all in step
```

- None is there until it was `put`. `birds:pos(i)` is where it is, `birds.count` how many there can be.
- For all of them together: `size`, `alpha`, `tint`, `faces_you`, `rises`, `material`, `values`, `remove()`.
- Copies are for looking at. What the pilot is to fly to is a thing of its own, with `target = true`.
- The triangles count as ever: 2000 copies of 100 triangles are more than can be drawn in one picture.
- Things of `scene.add` with the same model and look are drawn in one go as well; nothing has to be done for it.

## Shapes made by the script

```lua
local V = vector.create
local tent = assets.mesh({ V(0, 0, 0), V(2, 0, 0), V(0, 0, 3) }, { 1, 2, 3 })
scene.add(tent, { place = { at = V(0, 40, 5) } })
tent:change({ V(0, 0, 0), V(2, 0, 0), V(0, 1, 3) })    -- new corners, in flight; new faces too if there are other ones
```

- Corners are metres in the shape's own axes: x to its right, y the way it faces, z up. A face is three corner numbers.
- A third argument has more: `colors` and `uv`, one vector for each corner; `image`, a picture's file or what
  `assets.picture` gave; `smooth`; `unlit`; `one_side`, which leaves out the backs (seen from the front, the
  corners of a face go round against the clock).
- `size` is a factor here: 2 is twice as large as its corners say.
- One shape has at most 3000 triangles. Shapes and models together are 128 at most: **change one instead of making
  another in every picture**.
- About 3400 triangles can be new in one picture (more with shared corners and `smooth`). What is over that comes with the next ones.

## Shaders

A shader is a small function that the graphics chip works out for each place of the picture. It is written in GLSL.

```lua
local lava = assets.shader({
    pixel = [[
        vec4 color(vec2 uv, vec3 normal, float time) {
            float heat = texture2D(image, uv + time * 0.05).r;
            return vec4(vec3(1.0, 0.3, 0.05) * heat * glow, 1.0);
        }
    ]],
    image = "assets/lava.png",
    values = { glow = 0.8 },                           -- its own numbers: a number or a vector, 8 figures in all
})
beast.material = lava                                  -- nil: its own look again
beast.values = { glow = 0.4 }                          -- for this thing, at any moment
```

| In `pixel` | |
|---|---|
| `uv`, `normal`, `time` | The place in the texture; the way the surface faces, in the world (x east, y north, z up); seconds |
| `image` | The shader's picture, or the model's own where it has none |
| `base` | The colour the goggles would draw there, without the light |
| `place` | Where on the model, in metres: x to its right, y the way it faces, z up |
| `sunlight(normal)` | The light the goggles give their own models |

- `shape = [[ vec3 shape(vec3 pos, vec3 normal, float time) { return pos + ...; } ]]` moves the corners: waves, flags.
  No corner goes farther than `reach` metres (1 if you say nothing, 20 at the most).
- How much a thing covers stays the goggles' to say. With `see_through = true` the fourth figure of `color` can make it less.
- Functions of your own, `const` figures, `if` and `for` are there. A `for` has its number of turns written in it
  (`for (int i = 0; i < 8; i++) { ... }`), up to 64. There is no `while`, and no function that calls itself.
- `modkit-check` reads the text and says what is wrong with it. It cannot build it: **a shader is built on the goggles**,
  in a process of its own, while the pilot is on the ground. One that does not build, or takes longer than 12 ns for a
  place, ends the mod with the line in its text.
- Shaders have 4 ms of a picture together. What is over that is drawn without its shader, the nearest things are served
  first. So a costly shader is for small things; one that fills the view has to be simple.

## A world as you fly

A script can put up what it likes at any moment, so a course, a forest or a town can grow ahead of the pilot
from a few models. `rng.seed(417)` makes the same world every time. Take away what is behind, and mark only what
the pilot is to fly to as a `target`.

## A world that comes up

`scene.front(options)` sends a soft front over the world, as Worlds does. Before it there is nothing; at it things are
alight, rise the last metres into their place and fill in; behind it they stand as they are.

```lua
local rock = scene.add(cliff, { place = { at = V(0, 60, 0) }, rises = "edges" })
scene.front({ from = V(-40, 60, 0), way = V(1, 0, 0), at = 0, speed = 15, light = hud.colors.next })
```

- Only things and crowds with `rises` follow it. `"edges"`: the sides of its triangles light up as thin lines as well.
- The goggles draw it, and move it on by `speed` in every picture. Set once is enough; `at` is how far it is by now, for
  a mod that sets it each time. `scene.front(nil)`, once it is past everything: all of it stands.
- Keep things at `alpha = 0` until the front starts. Put them there a moment before: the goggles get them ready.
- What the pilot can hit or fly through is yours to say: nothing should count before it is there.

| Option | |
|---|---|
| `from`, `way` | Needed. A place, and the way it goes from there |
| `at`, `speed` | Metres it has gone, and metres a second (0 and 0) |
| `soft`, `rise` | How long its slope is (8), and from how far below things come up (2), metres |
| `foot`, `lean` | It comes to a place later the higher that is: `lean` metres for each metre over `foot` (1, and the height of `from`) |
| `slow`, `near`, `free` | Close to the quad things fill in slowly: nearer than `near` (8) over `slow` metres more (0), farther than `free` (25) none |
| `light` | The colour of its edge |

## Where things are is yours to decide

The goggles draw a thing where the script puts it: near the ground, far out, across the whole view. Nothing is moved, faded
or held back. We look at it when we approve a version for the catalog, so think of the pilot, who sees the real world
through your things:

- Nothing that leads low. `field.allowed(place, radius)` gives the nearest place where the pilot may fly.
- Leave the middle of the view free. The checker says when things cover half of it.

What no mod can change:

- The HUD and its warnings are always on top.
- The pilot takes a mod's things away, and back, by holding the button (USER1) for 2 s; for 5 s where the mod uses that button itself.
- The script runs in a closed box: no files, no network, no setting of the goggles.
- One that does not answer for half a second is ended: `MOD STOPPED`, and the plain picture stays.

## Limits

| | |
|---|---|
| The mod | 32 MB as a zip, 64 MB unpacked |
| Things | 1000 |
| Drawn in one picture | 30,000 triangles and 150 pieces. A model has one for each picture it uses, and one for its plain parts; things of the same model and look count once. Over that, the farthest are left out, and the checker says so |
| Copies | 2000 in all crowds |
| Shaders | 16; each of the two texts 16 KB |
| A model | 30,000 triangles; plan for 500 to 3000 when there are many |
| A texture | 1024 x 1024; a larger one is made smaller, and any other size is fitted to a power of two |
| Models and textures together | 64 MB on the chip (1024 x 1024 takes 4 MB) |
| Memory of the script | 64 MB |
| Reading all of it | 20 s on the goggles, with `LOADING` on the screen |

`modkit-check` flies the mod, says how much of this it used, and with `--pictures` shows what the pilot sees
(each triangle in one colour: the goggles show the whole texture).
