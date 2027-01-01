-- What the pilot sees of the three stations. The models are white and get the colours of the pilot's theme here.
-- look.draw is called in every picture: it puts up what is missing, and sets what has changed.
local V = vector.create
local look = {}

local PIXELS = 733                             -- of the picture 1 m is, 1 m away (1920 wide, 150 degrees)
local AMBER = V(1, 0.7, 0.15)
local LOOP = 5                                 -- metres: the loop drawn over the gate, its radius
local PARTS, TRAIL = 32, 14

-- Lines come in four thicknesses. A line w metres wide to each side (at thickness 1) is drawn at least so many
-- points of the picture wide, and at most so many.
local THICK = { 0.5, 1, 1.7, 2.8 }
local function lines(name, w, least, most)
    local all = { w = w, least = least, most = most, now = 2, model = {}, side = {} }
    for i = 1, #THICK do
        local m = assets.model(`assets/{name}-{i}.glb`)
        all.model[i], all.side[i] = m, math.max(m.length, m.width, m.height)
    end
    return all
end
local ring = lines("ring", 0.09, 1.2, 8)
local floor = lines("floor", 0.1, 1.8, 9)
local edges = lines("edges", 0.05, 1.2, 5)
local corners = lines("corners", 0.1, 2, 9)
local part = lines("part", 0.08, 1.6, 7)
local quad = lines("quad", 0.07, 1.6, 7)

local glow = assets.model("assets/ring-glow.glb")
local pane = assets.model("assets/pane.glb")
local hair = assets.model("assets/hair.glb")
local heart = assets.model("assets/heart.glb")
local spark = assets.model("assets/spark.glb")

-- The way down the tower: a thin bar from the top ring to the floor. Made here, for its height is the field's.
local function bar(long, r)
    return { V(r, 0, 0), V(0, r, 0), V(-r, 0, 0), V(0, -r, 0), V(r, 0, long), V(0, r, long), V(-r, 0, long), V(0, -r, long) }
end
local way = assets.mesh(bar(17, 0.07), { 1, 2, 6, 1, 6, 5, 2, 3, 7, 2, 7, 6, 3, 4, 8, 3, 8, 7, 4, 1, 5, 4, 5, 8 }, { unlit = true })
local way_long, way_thick = 17, 0.07

---- Things, by name

local things = {}                              -- what is up: { thing, model }

-- The scene is empty again.
function look.clear() things = {} end

local function is(name, model, at, options)
    local t = things[name]
    if t and (t.thing.gone or t.model ~= model) then
        t.thing:remove()
        t = nil
    end
    if t then return t.thing, false end
    options.place = { at = at, facing = options.facing or 0 }
    options.facing = nil
    t = { thing = scene.add(model, options), model = model }
    things[name] = t
    return t.thing, true
end

local function crowd(name, model, count)
    local t = things[name]
    if t and (t.thing.gone or t.model ~= model) then
        t.thing:remove()
        t = nil
    end
    if t then return t.thing, false end
    things[name] = { thing = scene.many(model, count), model = model }
    return things[name].thing, true
end

local function drop(name)
    local t = things[name]
    if t then
        t.thing:remove()
        things[name] = nil
    end
end

---- Small helpers

local function far(p) return math.max(0.5, vector.magnitude(p - drone.pos)) end
local function mix(a, b, k) return a + (b - a) * k end

-- Which thickness a line at p has. It stays as it is until another is clearly better. was: the one it has now.
local function thick(kind, p, was)
    local d = far(p)
    local want = math.log(math.clamp(kind.w * PIXELS / d, kind.least, kind.most) * d / (kind.w * PIXELS))
    if was and math.abs(want - math.log(THICK[was])) < 0.35 then return was end
    local best = 1
    for i, k in THICK do if math.abs(want - math.log(k)) < math.abs(want - math.log(THICK[best])) then best = i end end
    return best
end
local has = {}                                 -- the thickness of each, by name

-- One of the line models, as thick as it has to be from here. scale: times its own size.
local function line(name, kind, p, scale, options)
    has[name] = thick(kind, p, has[name])
    local i = has[name]
    options.size = kind.side[i] * scale
    return is(name, kind.model[i], p, options)
end

-- Words over a place, while it is not too near and not too far. Every station is also a dot on the map.
local function words(name, station, over, text, tint, near)
    local t = is(name, spark, station, { size = 0.02, alpha = 0, target = "dot" })
    local w = is(name .. " words", spark, over, { size = 0.02, alpha = 0, label_size = 24 })
    local d = far(over)
    w.label = if d > near + 2 and d < 150 then text else ""
    w.label_tint = tint
end

-- A ring of light, as every gate of the goggles is: the bright line, the light about it, a pane, and thin rings that
-- slide to its middle. slot: 1 to 5, its place in the crowd of those. flash: 1 as it is flown, then less.
local function hoop(name, slot, at, turn, colour, light, inside, flash)
    local text = hud.colors.text
    local r = line(name, ring, at, 1, { facing = turn.facing, pitch = turn.pitch, solid = false })
    r.tint, r.alpha = mix(colour, text, 0.35 + 0.5 * flash), light
    local g = is(name .. " glow", glow, at, { facing = turn.facing, pitch = turn.pitch, solid = false })
    g.tint, g.alpha = colour, math.min(1, light * (1 + 1.5 * flash) * 0.85)
    local slides = crowd("slides", hair, 15)
    local hearts = crowd("hearts", heart, 5)
    if inside <= 0 then
        drop(name .. " pane")
        for k = 1, 3 do slides:hide(3 * slot - 3 + k) end
        hearts:hide(slot)
        return
    end
    local p = is(name .. " pane", pane, at, { facing = turn.facing, pitch = turn.pitch, solid = false })
    p.tint, p.alpha = colour, math.min(1, inside * (0.35 + 1.6 * flash))
    for k = 1, 3 do
        local i, ph = 3 * slot - 3 + k, ((k - 1) / 3 - time.now * 0.25 * (1 + 3 * flash)) % 1
        slides:hide(i)                         -- (put anew, so that it does not glide back from the middle to the rim)
        if ph >= 0.12 then
            slides:put(i, at, turn.facing, hair.width * 3 * 0.95 * ph, turn.pitch)
            slides:paint(i, colour, math.min(1, math.sin(ph * math.pi) * 0.7 * inside * (1 + flash)))
        end
    end
    hearts:put(slot, at, turn.facing, heart.width, turn.pitch)
    hearts:paint(slot, colour, 0.9 * inside)
end

---- The stations

local FLAT = { facing = 0, pitch = 90 }

local function draw_tower(t)
    local c = hud.colors
    -- The floor, amber, and brighter while the pilot has to pull out. The way down is a thin line.
    has.floor = if t.pull_out then 4 else thick(floor, t.foot, has.floor)
    local f = is("floor", floor.model[has.floor], t.foot, { pitch = 90 })
    f.tint, f.alpha = AMBER, if t.pull_out then 1 else 0.8
    local long = t.ring[1].z - t.foot.z
    local d = far(V(t.foot.x, t.foot.y, math.clamp(drone.pos.z, t.foot.z, t.ring[1].z)))
    local r = 0.72 * math.clamp(0.1 * PIXELS / d, 1.2, 5) * d / PIXELS
    if long ~= way_long or r > way_thick * 1.15 or r < way_thick / 1.15 then
        way_long, way_thick = long, r
        way:change(bar(long, r))
    end
    local w = is("way", way, t.foot, { alpha = 0.5 })
    w.tint = c.after
    for i = 1, t.rings do
        local rank = i - 1 - t.through
        local goal = rank == 0 and not t.pulling
        hoop("ring " .. i, i, t.ring[i], FLAT, if goal then c.next elseif rank == 1 then c.after else c.quiet,
            if goal then 1 else 0.6, if goal then 0.4 else 0.12, 0)
    end
    words("tower", t.ring[1], t.ring[1] + V(0, 0, 2), "DIVE", c.text, 14)
    -- The pilot is led to a ring only in a dive.
    if t.through > 0 and not t.pulling then
        local a = is("aim", spark, t.ring[t.through + 1], { size = 0.02, alpha = 0, target = true })
        a.pos = t.ring[t.through + 1]
    else
        drop("aim")
    end
end

local shown, shown_at, shown_turn = nil, 0, -1  -- the move that is flown in the box, since when, and which time round

local function draw_move(b, k)
    local c = hud.colors
    local m = b.move
    local alpha = math.clamp((far(b.pos) - b.side * 0.6) / 6, 0, 1)      -- not in the way once the real quad is near
    if not m or alpha == 0 then
        drop("quad")
        drop("trail")
        return
    end
    if m ~= shown then shown, shown_at, shown_turn = m, time.now, -1 end
    local count = #m.path / 3
    local since, period = time.now - shown_at, count / 30 + 0.9          -- (a rest between one showing and the next)
    local turn = math.max(0, since // period)
    local at = math.clamp(since - turn * period, 0, period)              -- (never a hair under 0)
    local q, new = line("quad", quad, b.pos, k, { facing = b.yaw })
    if new or turn ~= shown_turn then
        shown_turn = turn
        q:play(m.clip, { from = math.min(at, (count - 1) / 30) })
    end
    q.tint, q.alpha = mix(c.next, c.text, 0.4), alpha
    -- Where it has just been.
    local right, ahead = V(math.sin(math.rad(b.yaw + 90)), math.cos(math.rad(b.yaw + 90)), 0), V(math.sin(math.rad(b.yaw)), math.cos(math.rad(b.yaw)), 0)
    local trail, first = crowd("trail", spark, TRAIL)
    if first then trail.faces_you = true end
    local now = math.min(count - 1, at * 30 // 1)
    local size = math.max(0.16, 4 * far(b.pos) / PIXELS)
    for i = 1, TRAIL do
        local j = 3 * (now - i + 1)
        trail:hide(i)
        if j >= 0 then
            trail:put(i, b.pos + (right * m.path[j + 1] + V(0, 0, m.path[j + 2]) + ahead * m.path[j + 3]) * k, nil, size)
            trail:paint(i, c.next, 0.7 * (1 - (i - 1) / TRAIL) * alpha)
        end
    end
end

local function draw_box(b)
    local c = hud.colors
    local k = b.side / 12
    local lit = math.max(0, 1 - (time.now - b.lit_at) / 0.6)
    local colour = if b.inside then c.next else c.after
    local e = line("edges", edges, b.pos, k, {})
    e.tint, e.alpha = colour, 0.3 + 0.5 * lit
    local s = line("corners", corners, b.pos, k, {})
    s.tint, s.alpha = mix(colour, c.text, lit), 0.95
    draw_move(b, k)
    words("box", b.pos, b.pos + V(0, 0, b.side / 2 + 1.5), b.asked or "", if b.inside then c.next else c.text, b.side)
end

local loop_way = 0

local function draw_gate(g)
    local c = hud.colors
    local on, d = g.looping, far(g.pos)
    local lit = math.max(0, 1 - (time.now - g.lit_at) / 0.6)
    local colour = if on then c.next else c.after
    hoop("gate", 5, g.pos, { facing = g.facing, pitch = 0 }, colour, if on then 1 else 0.7, if on then 0.35 elseif d < 45 then 0.15 else 0, lit)
    words("gate dot", g.pos, g.pos + V(0, 0, g.radius + 0.8), "LOOP", if on then c.next else c.text, 14)
    -- The loop: out of the gate, up and over and back down to it, the way the quad goes.
    if d >= 110 then
        drop("loop")
        return
    end
    has.loop = thick(part, g.pos, has.loop)
    local parts, new = crowd("loop", part.model[has.loop], PARTS)
    local dir = if on then g.dir elseif vector.dot(drone.pos - g.pos, g.normal) > 0 then -1 else 1
    if new or dir ~= loop_way then
        loop_way = dir
        local mid, ahead = g.pos + V(0, 0, LOOP), g.normal * dir
        for i = 1, PARTS do
            local a = 2 * math.pi * (0.1 + 0.8 * (i - 0.5) / PARTS)      -- (not across the gate's own middle)
            local to = ahead * math.cos(a) + V(0, 0, math.sin(a))
            parts:hide(i)
            parts:put(i, mid + (V(0, 0, -math.cos(a)) + ahead * math.sin(a)) * LOOP * 0.997, math.deg(math.atan2(to.x, to.y)), part.side[has.loop], math.deg(math.asin(math.clamp(to.z, -1, 1))))
        end
    end
    local alpha = math.min(1, (110 - d) / 30) * (if on then 0.95 else 0.5)
    for i = 1, PARTS do
        parts:paint(i, colour, alpha * (if ((i - 1) / 4 - time.now * 1.5) % 1 > 0.5 then 1 else 0.3))
    end
end

look.thing, look.drop, look.words = is, drop, words
-- The bright line of a gate's ring, at another radius.
function look.ring(name, at, r, options) return line(name, ring, at, r / 3, options) end

function look.draw(tower, box, gate)
    if gate.placed then draw_gate(gate) end
    if box.placed then draw_box(box) end
    if tower.placed then draw_tower(tower) end
end

return look
