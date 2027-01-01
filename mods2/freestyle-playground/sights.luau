-- What the pilot sees of the structures: the body, what is under it down to the ground, and light round its openings.
local look = require("look")
local structures = require("structures")
local V = vector.create
local sights = {}

local THICK = 0.28                             -- metres: the light round an opening
local TILE = 6                                 -- metres a picture of concrete or metal covers

-- Four bars round a place w wide and h high, across the way it faces.
local function frame(w, h)
    local at, faces = {}, {}
    local t = THICK / 2
    local function bar(x0, z0, x1, z1)
        local n = #at
        for _, y in { -t, t } do
            for _, c in { { x0, z0 }, { x1, z0 }, { x1, z1 }, { x0, z1 } } do table.insert(at, V(c[1], y, c[2])) end
        end
        for _, f in { { 1, 2, 3, 4 }, { 5, 6, 7, 8 }, { 1, 2, 6, 5 }, { 2, 3, 7, 6 }, { 3, 4, 8, 7 }, { 4, 1, 5, 8 } } do
            for _, i in { 1, 2, 3, 1, 3, 4 } do table.insert(faces, n + f[i]) end
        end
    end
    local x, z = w / 2, h / 2
    bar(-x - t, z - t, x + t, z + t)
    bar(-x - t, -z - t, x + t, -z + t)
    bar(-x - t, -z + t, -x + t, z - t)
    bar(x - t, -z + t, x + t, z - t)
    return assets.mesh(at, faces, { unlit = true })
end

local FAR = 55                                 -- metres to its middle: from there on its light shape does, without pictures

local model, legs, frames = {}, {}, {}
for id, d in structures do
    model[id] = { near = assets.model(`assets/{d.model}.glb`), far = assets.model(`assets/{d.model}-far.glb`), is_far = false }
    legs[id] = { mesh = assets.mesh({ V(0, 0, 0), V(0.01, 0, 0), V(0, 0, 0.01) }, { 1, 2, 3 }, { uv = { V(0, 0, 0), V(0, 0, 0), V(0, 0, 0) }, image = `assets/{d.legs.look}.png` }), high = 0 }
    for _, g in d.gates do
        if g.w and not g.hidden then
            g.frame = `{g.w} {g.h}`
            frames[g.frame] = frames[g.frame] or frame(g.w, g.h)
        end
    end
end

-- The same columns as the body's lowest, so many metres high.
local function columns(d, high)
    local at, uv, faces = {}, {}, {}
    local function side(a, b, wide)            -- two places at the foot and the two over them
        local n = #at
        for _, c in { a[1], b[1], b[2], a[2] } do table.insert(at, c) end
        for _, c in { V(0, high, 0), V(wide, high, 0), V(wide, 0, 0), V(0, 0, 0) } do table.insert(uv, c / TILE) end
        for _, i in { 1, 2, 3, 1, 3, 4 } do table.insert(faces, n + i) end
    end
    local l = d.legs
    if l.round then
        for i = 1, 24 do
            local function edge(k)
                local a = k * math.pi / 12
                local r = l.round + high * 0.04
                return { V(r * math.sin(a), r * math.cos(a), 0), V(l.round * math.sin(a), l.round * math.cos(a), high) }
            end
            side(edge(i), edge(i - 1), 1.55)
        end
        return at, faces, uv
    end
    for _, c in l.columns do
        local out = (c[5] or 0) * high * math.sign(c[2])
        local function edge(i, j) return { V(c[1] + i * c[3], c[2] + out + j * c[4], 0), V(c[1] + i * c[3], c[2] + j * c[4], high) } end
        side(edge(-1, -1), edge(1, -1), 2 * c[3])
        side(edge(1, -1), edge(1, 1), 2 * c[4])
        side(edge(1, 1), edge(-1, 1), 2 * c[3])
        side(edge(-1, 1), edge(-1, -1), 2 * c[4])
    end
    if l.across then                           -- what goes across between the posts of a mast
        local n = math.max(1, math.round(high / 2.6))
        for k = 0, n - 1 do
            for i = 1, 4 do
                local a, b = l.columns[i], l.columns[i % 4 + 1]
                if k % 2 == 1 then a, b = b, a end
                local p, q, t = V(a[1], a[2], k * high / n), V(b[1], b[2], (k + 1) * high / n), V(0, 0, 0.2)
                side({ p, p + t }, { q - t, q }, 0.2)
            end
        end
    end
    return at, faces, uv
end

-- The scene is empty again, or all of it stands at another height.
function sights.clear() for _, l in legs do l.high = 0 end end

local function mix(a, b, k) return a + (b - a) * k end

local function draw(id, s)
    local d, c = s.def, hud.colors
    -- Dense from afar. Near it, and in it, the pilot sees through it: what is really there matters more.
    local p = drone.pos - s.pos
    local aside = math.sqrt(p.x ^ 2 + p.y ^ 2) - d.wide * 0.8
    local function seen(away) return mix(0.28, 1, math.clamp((away - 2) / 14, 0, 1)) end
    local dense = seen(math.max(aside, p.z - d.high, 3 - p.z))
    local m = model[id]
    m.is_far = vector.magnitude(p - V(0, 0, 14)) > (if m.is_far then FAR else FAR + 5)
    local body = look.thing(id, if m.is_far then m.far else m.near, s.pos, { facing = s.facing, solid = false })
    body.alpha = dense
    local l = legs[id]
    local high = s.pos.z + d.legs.top - s.ground
    if high > 0.3 then
        if math.abs(high - l.high) > 0.05 then
            l.high = high
            local at, faces, uv = columns(d, high)
            l.mesh:change(at, faces, { uv = uv })
        end
        local under = look.thing(id .. " legs", l.mesh, V(s.pos.x, s.pos.y, s.ground), { facing = s.facing, solid = false })
        under.alpha = seen(math.max(aside, p.z - 3))
        under.tint = d.legs.tint
    else
        look.drop(id .. " legs")
    end
    local lit = math.max(0, 1 - (time.now - s.lit_at) / 0.8)
    for i, g in d.gates do
        if not g.hidden then
            local name = `{id} {i}`
            local first = not s.line and s.next(i)
            local goal = s.line and s.next(i)
            -- (a hoop of the mast is there anyway: light only where the pilot goes now)
            if g.r and not (goal or first) then
                look.drop(name)
                continue
            end
            local t
            local way = s.turn(g.out)
            local facing = if g.flat then s.facing else math.deg(math.atan2(way.x, way.y))
            local pitch = if g.flat then 90 else math.deg(math.asin(way.z))
            if g.frame then
                t = look.thing(name, frames[g.frame], s.world(g.at), { facing = facing, pitch = pitch, solid = false })
            else
                t = look.ring(name, s.world(g.at), g.r, { facing = facing, pitch = pitch, solid = false })
            end
            t.tint = mix(if goal then c.next elseif first and not g.dim then c.after else c.quiet, c.text, lit)
            t.alpha = if goal or lit > 0 then 1 elseif first and not g.dim then 0.8 else 0.4
        end
    end
    look.words(id .. " name", s.pos + V(0, 0, 14), s.pos + V(0, 0, d.high + 1.5), s.name, if s.line then c.next else c.text, d.wide + 6)
end

-- stations: by the names of structures.luau.
function sights.draw(stations)
    for id, s in stations do if s.placed then draw(id, s) end end
end

return sights
