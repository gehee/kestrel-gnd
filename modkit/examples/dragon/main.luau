-- LAVA DRAGON: an example with an animation, a look of its own, a crowd and a shape made in flight.
-- Models, pictures and shaders are read here, at the top, while the pilot is still on the ground.
local V = vector.create
local dragon = assets.model("assets/dragon.glb")       -- with two animations: "fly" and "glide"

-- Its skin: glowing cracks that creep over dark rock. glow is set from the game, below.
local lava = assets.shader({
    pixel = [[
        vec4 color(vec2 uv, vec3 normal, float time) {
            float heat = texture2D(image, uv * 0.5 + vec2(0.0, time * 0.06)).r;
            vec3 rock = vec3(0.13, 0.09, 0.09) * sunlight(normal);
            return vec4(rock + vec3(1.0, 0.32, 0.04) * heat * glow, 1.0);
        }
    ]],
    image = "assets/lava.png",
    values = { glow = 0.8 },
})

-- An ember: a small shape of eight triangles, made here from its corners.
local ember = assets.mesh(
    { V(1, 0, 0), V(-1, 0, 0), V(0, 1, 0), V(0, -1, 0), V(0, 0, 1), V(0, 0, -1) },
    { 1, 3, 5, 3, 2, 5, 2, 4, 5, 4, 1, 5, 3, 1, 6, 2, 3, 6, 4, 2, 6, 1, 4, 6 },
    { unlit = true })

-- The trail behind it: a ribbon of STEPS pieces, given new corners in every picture.
local STEPS = 24
local corners, colours, faces = {}, {}, {}
for i = 0, STEPS do
    local hot = 1 - i / STEPS
    corners[2 * i + 1], corners[2 * i + 2] = V(0, -i, 0), V(0, -i, 0.1)
    colours[2 * i + 1], colours[2 * i + 2] = V(hot, 0.35 * hot, 0), V(hot, 0.35 * hot, 0)
    if i < STEPS then
        local a = 2 * i + 1
        for _, k in { a, a + 1, a + 2, a + 1, a + 3, a + 2 } do table.insert(faces, k) end
    end
end
local ribbon = assets.mesh(corners, faces, { colors = colours, unlit = true })

local COUNT = 5        -- touches in a run
local EMBERS = 80

local mode = {}
local beast, trail, embers
local touched, began, ended = 0, nil, nil
local been, spark, nextOne = {}, {}, 1

local function call(near, far)
    if field.indoor then near, far = 3, 5 end
    beast = scene.add(dragon, {
        place = { ahead = { near, far } },
        size = if field.indoor then 0.8 else 9,
        material = lava,
        target = true,                                 -- an arrow points to it
    })
    beast:play("fly", { loop = true })
    been = {}
end

function mode.start()
    touched, began, ended = 0, nil, nil
    spark, nextOne = {}, 1
    embers = scene.many(ember, EMBERS, { size = if field.indoor then 0.02 else 0.12 })
    trail = scene.add(ribbon, { place = { at = V(0, 0, 0) } })
    call(35, 60)
end

local function touch()
    -- Where it was, a burst of embers.
    for _ = 1, 40 do
        spark[nextOne] = { pos = beast.middle, way = V(rng.range(-1, 1), rng.range(-1, 1), rng.range(-0.3, 1)) * beast.size, till = time.now + rng.range(0.5, 1.5) }
        nextOne = nextOne % EMBERS + 1
    end
    beast:remove()
    touched += 1
    began = began or time.now
    sound.play("pass")
    hud.flash(`{touched} / {COUNT}`)
    if touched == COUNT then
        ended = time.now
        trail:remove()
        best.submit(ended - began)
    else
        call(40, 90)
    end
end

local function fly(dt)
    -- It circles on the side of its place that is towards the take-off, so that it never leaves the field.
    local round = if field.indoor then 0 else 8
    if not beast.data.centre then
        local p = beast.pos
        local out = if math.abs(p.x) + math.abs(p.y) > 1 then vector.normalize(V(p.x, p.y, 0)) else V(0, 1, 0)
        beast.data.centre = p - out * round + V(0, 0, if round > 0 then 1 else 0)   -- (leaning brings its middle down a little)
        beast.data.turn = math.deg(math.atan2(out.x, out.y))
    end
    beast.data.turn += 32 * dt
    local a = math.rad(beast.data.turn)
    beast.pos = beast.data.centre + V(math.sin(a), math.cos(a), 0) * round
    beast.facing = beast.data.turn + 90
    beast.roll = if round > 0 then 25 else 0
    beast.values = { glow = 0.8 + 0.3 * math.sin(time.now * 5) }

    -- The ribbon goes through where its tail was, the newest first.
    local tail = beast.middle - beast.forward * (0.45 * beast.size)
    table.insert(been, 1, tail)
    been[STEPS + 2] = nil
    for i = 0, STEPS do
        local p = been[i + 1] or been[#been]
        local up = V(0, 0, 0.05 * beast.size * (1 - i / STEPS) + 0.001)
        corners[2 * i + 1], corners[2 * i + 2] = p - up, p + up
    end
    ribbon:change(corners)

    if rng.range(0, 1) < 20 * dt then
        spark[nextOne] = { pos = tail, way = V(rng.range(-1, 1), rng.range(-1, 1), rng.range(0, 1)), till = time.now + 1.2 }
        nextOne = nextOne % EMBERS + 1
    end
    if vector.magnitude(beast.middle - drone.pos) < beast.size * 0.45 then touch() end
end

function mode.update(dt)
    for i, s in spark do
        if time.now > s.till then
            embers:hide(i)
            spark[i] = nil
        else
            s.pos += s.way * dt
            embers:put(i, s.pos)
            embers:paint(i, V(3, 1 + s.till - time.now, 0.3), math.min(1, 2 * (s.till - time.now)))
        end
    end
    if not ended and beast.up then fly(dt) end         -- up: it has found its place
end

function mode.show()
    if ended then
        hud.title(`{COUNT} TOUCHES IN {string.format("%.1f", ended - began)} S`)
        hud.sub("LAND, OR PRESS AGAIN")
        return
    end
    hud.title(if began then string.format("%.1f", time.now - began) else "LAVA DRAGON")
    hud.sub(`{touched} / {COUNT}`)
end

function mode.again()
    scene.clear()
    mode.start()
end

return mode
