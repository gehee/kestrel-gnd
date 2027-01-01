-- BALLOONS: an example with a model of its own. Ten hot-air balloons, against the clock.
-- Models are read here, at the top, while the pilot is still on the ground.
local balloon = assets.model("assets/balloon.glb")

local COUNT = 10       -- to pop in a run
local UP = 4           -- in the air at a time
local COLOURS = {
    vector.create(1, 1, 1),
    vector.create(0.6, 0.9, 1.3),
    vector.create(1.2, 1.1, 0.5),
    vector.create(0.7, 1.2, 0.7),
}

local mode = {}
local up = {}                  -- the balloons there are
local popped, began, ended = 0, nil, nil

local function size() return if field.indoor then 0.8 else 9 end

local function launch(near, far)
    if field.indoor then near, far = 3, 5 end
    local b = scene.add(balloon, {
        place = { ahead = { near, far } },
        size = size(),
        tint = COLOURS[rng.int(1, #COLOURS)],
        facing = rng.range(0, 360),
        target = true,         -- an arrow points to it
    })
    b.data.turn = rng.range(-20, 20)
    b.data.bob = rng.range(0, 6)
    table.insert(up, b)
end

function mode.start()
    up = {}
    popped, began, ended = 0, nil, nil
    launch(30, 60)
end

local function pop(i)
    local b = table.remove(up, i)
    b:remove()
    popped += 1
    began = began or time.now
    sound.play("pass")
    hud.flash(`{popped} / {COUNT}`)
    if popped == COUNT then
        ended = time.now
        for _, other in up do other:remove() end
        up = {}
        best.submit(ended - began)
    end
end

function mode.update(dt)
    if ended then return end
    while popped + #up < COUNT and #up < UP and popped > 0 do launch(35, 90) end
    for i = #up, 1, -1 do
        local b = up[i]
        if b.up then           -- it has found its place
            b.data.y0 = b.data.y0 or b.pos.z
            b.facing += b.data.turn * dt
            if not field.indoor then
                b.pos = vector.create(b.pos.x, b.pos.y, b.data.y0 + 1.5 + 1.5 * math.sin(time.now * 0.6 + b.data.bob))
            end
            if vector.magnitude(b.middle - drone.pos) < b.size * 0.45 then pop(i) end
            if ended then return end
        end
    end
end

function mode.show()
    if ended then
        hud.title(`{COUNT} BALLOONS IN {string.format("%.1f", ended - began)} S`)
        hud.sub("LAND, OR PRESS AGAIN")
        return
    end
    hud.title(if began then string.format("%.1f", time.now - began) else "BALLOONS")
    hud.sub(`{popped} / {COUNT}`)
end

function mode.again()
    scene.clear()
    mode.start()
end

return mode
