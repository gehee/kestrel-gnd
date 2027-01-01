-- The machines: they come up about the quad, hold their place, take aim and fire. Which come, how they behave and what
-- a hit takes is said by the rules (main.luau); they are told what happened with on.wave(), on.aim(kind),
-- on.struck(kind) and on.down(kind). Where a machine may be is worked out here: 3 m over the ground or higher, inside the
-- field, apart from each other, and none is anything to fly at.
local V = vector.create
local Camera = require("camera")
local Look = require("look")
local Ink = require("ink")

local Machines = {}
Machines.on = {}

-- In a room, metres; outdoors all of it is so many times as large and as far off:
local OUTDOORS = 9
local NEAR, FAR, HEAVY = 2.4, 4.2, 3.2      -- a new one, from the quad; a heavy one no nearer than this
local WALL, FENCE = 0.6, 2                  -- from a wall; and from a play area's edge, over its own half width
local APART, APART_DEG = 1.0, 22            -- from each other, and as seen from the quad
local TOO_NEAR, LOST = 1.3, 6.5             -- nearer, or farther: it goes, and comes up elsewhere
local LEVEL, FIND = 6, 0.8                  -- seconds: in a room they follow the quad's height, this slowly; with none up yet
local HOME = 14                             -- outdoors, from the take-off: the pilot is there (metres as they are)
local COMES, GOES, GONE = 1.1, 0.5, 0.9     -- seconds: coming up, going, and falling apart
local FLIES = 0.4                           -- a machine's shot, on its way
local MOST_UP = 4
Machines.lost = LOST

local RADIUS = { scout = 0.20, warden = 0.33, overseer = 0.45 }     -- of what can be hit
local SIZE = { scout = 1.1, warden = 1.1, overseer = 1.4 }          -- of a model
Machines.radius = RADIUS

local k = OUTDOORS                          -- how large all of it is now
local health, posts = {}, nil
local up, wrecks, shots = {}, {}, {}        -- machines, what is left of others, and their shots on the way
local queue, head, waiting = {}, 1, false   -- the squad: which is next; and that it has not begun to come up
local how = {}
local next_t, aim_t, serial, halted = 0, 0, 0, false
Machines.no_room = false                    -- nowhere to put one, in a play area
local level_z, level_ok = 0, false          -- the quad's height lately
local free_slot = {}                        -- a machine's lights and things have a number, 1 to 8
local aimed = nil                           -- the one in the sight

-- What is drawn round them, one of each for each machine that may be up.
local rings, holds, arrows = {}, Ink.new(), {}
for i = 1, MOST_UP do rings[i] = { ink = Ink.new() } end
local hold
local function arrow_of(color)
    local ink = Ink.new()
    ink:clear()
    local function head(tip, back, half, c, near)       -- (its tip at 0, 0, pointing up)
        ink:quad(0, -tip, half, back, 0, back, -half, back, c, near)
    end
    head(0.12, 0.88, 0.76, Look.GROUND, 0)
    head(0, 1, 0.6, color, 0.03)
    ink:done()
    return ink.mesh
end
local RED_ARROW, ORANGE_ARROW = arrow_of(Look.RED), arrow_of(Look.ORANGE)

local function flat(a, b) return math.sqrt((b.x - a.x) ^ 2 + (b.y - a.y) ^ 2) end
local function way(a, b) return math.atan2(b.x - a.x, b.y - a.y) end      -- radians, from north to the east
local function wrap(a) return a - 2 * math.pi * math.round(a / (2 * math.pi)) end
Machines.flat, Machines.way, Machines.wrap = flat, way, wrap

---- Where one may be

-- How far c is inside a shape of corners in their order: to its nearest edge. Below 0: outside.
local function room_at(corners, c)
    local within, least = false, 1e9
    local a = corners[#corners]
    for _, b in corners do
        if (a.y > c.y) ~= (b.y > c.y) and c.x < a.x + (b.x - a.x) * (c.y - a.y) / (b.y - a.y) then within = not within end
        local ex, ey = b.x - a.x, b.y - a.y
        local q = math.clamp(((c.x - a.x) * ex + (c.y - a.y) * ey) / math.max(1e-9, ex * ex + ey * ey), 0, 1)
        least = math.min(least, math.sqrt((a.x + ex * q - c.x) ^ 2 + (a.y + ey * q - c.y) ^ 2))
        a = b
    end
    return if within then least else -least
end
-- There is room at c for something so wide to each side: in the room, the play area or the field. (Reckoned here, as many places
-- are tried; what is chosen the goggles are asked about, in lift.)
local function inside(c, margin)
    local area = field.area
    if area then return room_at(area, c) >= margin + (if field.indoor then 0 else FENCE) end
    return field.indoor or flat(field.home, c) <= field.radius - margin
end
-- A post's distance from a wall: a small room has less.
local function post_wall()
    local area = field.area
    return if area then math.min(1, flat(area[1], area[2]) / 4) else 1
end
-- So high (over the take-off) at c; outdoors 3 m and more over the ground as far as that is known, and under the ceiling. nil: outside.
local function high(c, h)
    local at = V(c.x, c.y, field.home.z + h)
    return if field.indoor then at else field.allowed(at, 0.5 * k)
end

local function free(c, near, but)
    local b = drone.pos
    if flat(b, c) < near * k * 0.75 then return false end
    if but and math.abs(wrap(way(b, c) - way(b, but.pos))) < math.rad(APART_DEG) then return false end
    for _, m in up do
        if m ~= but and (flat(m.pos, c) < APART * k or math.abs(wrap(way(b, c) - way(b, m.pos))) < math.rad(APART_DEG)) then return false end
    end
    return true
end
-- As high as brings it towards the middle of the picture, of a quad that stands level.
local function lift(c)
    local over = math.tan(Camera.level) * flat(drone.pos, c) + rng.range(-0.15, 0.25) * k
    if field.indoor then return V(c.x, c.y, level_z + over) end
    return high(c, drone.height + over)
end
-- Up to so many places in the play area with room for one, none near the pilot; at random, and all over it if there is none by luck.
local function spots(most)
    local area, list = field.area, {}
    local x0, y0, x1, y1 = 1e9, 1e9, -1e9, -1e9
    for _, c in area do x0, y0, x1, y1 = math.min(x0, c.x), math.min(y0, c.y), math.max(x1, c.x), math.max(y1, c.y) end
    local function try(x, y)
        local c = V(x, y, 0)
        if flat(field.home, c) >= HOME and inside(c, 0.5 * k) then table.insert(list, c) end
    end
    for _ = 1, 4 * most do
        try(rng.range(x0, x1), rng.range(y0, y1))
        if #list >= most then return list end
    end
    if #list > 0 then return list end
    for i = 0, 399 do try(x0 + (x1 - x0) * (i % 20 + 0.5) / 20, y0 + (y1 - y0) * (i // 20 + 0.5) / 20) end
    return list
end

-- Somewhere for a machine; nil: nowhere, now. but: the one that goes there from somewhere else.
local function place(heavy, but)
    local b, near = drone.pos, if heavy then HEAVY else NEAR
    local ahead = math.atan2(drone.forward.x, drone.forward.y)
    Machines.no_room = false
    -- One that is free, rather ahead and near.
    local best, at = -1e9, nil
    local function weigh(c)
        local d = flat(b, c)
        if d > LOST * k or not free(c, near, but) then return end
        local q = rng.unit() - math.abs(wrap(way(b, c) - ahead)) - math.max(0, d - FAR * k) / 10
        if q >= best then best, at = q, c end
    end
    -- The pilot's own posts, if there are: one that is free, rather ahead and near. None is: anywhere, as without them.
    if posts and #posts > 0 then
        local margin = if field.indoor then post_wall() else 0.5 * k
        for _, post in posts do
            if inside(post, margin) then weigh(post) end
        end
        if at then return if field.indoor then lift(at) else high(at, at.z - field.home.z) end
    end
    if field.bounded and field.area and not field.indoor then
        local list = spots(40)
        Machines.no_room = #list < 2
        for _, c in list do weigh(c) end
        return if at then lift(at) else nil
    end
    -- Ahead of where it looks at first; with "sides", now and then to the sides too; and where there is no room there, all round.
    for round = if how.sides > 0 and rng.unit() < how.sides then 1 else 0, 2 do
        for _ = 1, 40 do
            local off = rng.range(-1, 1) * (if round == 0 then math.rad(65) elseif round == 1 then math.rad(110) else math.pi)
            local d = rng.range(if round == 2 then near * 0.75 else near, FAR) * k
            local c = b + V(math.sin(ahead + off) * d, math.cos(ahead + off) * d, 0)
            if free(c, near, but) and inside(c, if field.indoor then WALL else 0.5 * k) and (field.indoor or flat(field.home, c) >= HOME) then
                return lift(c)
            end
        end
    end
    return nil
end

---- What the rules say to them

function Machines.start(whole, places)
    k = if field.indoor then 1 else OUTDOORS
    Machines.scale = k
    health, posts = whole, places
    up, wrecks, shots, queue = {}, {}, {}, {}
    head, waiting, halted, aimed, level_ok = 1, false, false, nil, false
    how = { at_once = 2, rest = { 2.5, 5.5 }, pace = 1, aim = 3.2, gap = 2.6, aiming = 1, sides = 0 }
    aim_t = time.now
    free_slot = { 1, 2, 3, 4, 5, 6, 7, 8 }
    local nowhere = { at = Camera.eye }
    for _, r in rings do r.thing = scene.add(r.ink.mesh, { place = nowhere, alpha = 0 }) end
    hold = scene.add(holds.mesh, { place = nowhere, alpha = 0 })
    for i = 1, MOST_UP + 1 do
        arrows[i] = scene.add(if i > MOST_UP then ORANGE_ARROW else RED_ARROW, { place = { at = V(0, 1, 0) }, alpha = 0, in_view = true })
    end
end

-- A squad, one after the other as there is room. What was still to come of the one before does not.
function Machines.send(list, opts)
    for key, v in opts do how[key] = v end
    queue, head, waiting = list, 1, #list > 0
    next_t = time.now + opts.after
end

-- They stand down: none takes aim, fires, comes or goes, or can be fired at.
function Machines.halt()
    halted, aimed, shots = true, nil, {}
    for _, m in up do m.aims = nil end
end

function Machines.count() return #up end
function Machines.left() return #queue - head + 1 + #up end
function Machines.targets() return if halted then {} else up end
function Machines.aim(m) aimed = m end
function Machines.aimed() return aimed end

local function rest(t) return t + rng.range(how.rest[1], how.rest[2]) * how.pace end

-- So much is taken from it. One that takes aim is put off it; with nothing left it is downed.
function Machines.harm(m, by)
    local t = time.now
    m.hp -= by
    m.hit = t
    if m.aims then m.aims, m.next = nil, rest(t) end
    if m.hp > 0 then return end
    table.remove(up, table.find(up, m))
    if aimed == m then aimed = nil end
    m.gone = t
    m.thing:remove()
    m.thing = scene.add(Look.wreck[m.kind], { place = { at = m.pos }, size = Look.size(Look.wreck[m.kind], m.size), material = Look.armour })
    m.thing:play("down")
    table.insert(wrecks, m)
    Machines.on.down(m.kind)
end

---- Each picture

local function raise(t)
    local kind = queue[head]
    local at = place(kind ~= "scout", nil)
    if not at then return false end
    local m = { kind = kind, pos = at, over = at.z - level_z, hp = health[kind], born = t, hit = -1e9, next = rest(t + COMES), slot = table.remove(free_slot) }
    m.side = if rng.unit() < 0.5 then -1 else 1
    m.size = SIZE[kind] * k
    m.thing = scene.add(Look.model[kind], { place = { at = at }, size = Look.size(Look.model[kind], m.size), material = Look.coming, alpha = 0,
        target = "dot" })                           -- (on the map; the arrows here are the game's own)
    m.thing:play("come")
    table.insert(up, m)
    head += 1
    return true
end

-- Without a barometer the height is off by half a metre in ten seconds and more, and machines held to it would sink
-- through the floor or leave the picture. So in a room they keep to the quad's own; slowly: a small quad goes up and
-- down by half a metre every few seconds, and they must not.
local function keep_level(dt)
    if not field.indoor then return end
    if not level_ok then level_z = drone.pos.z end
    level_ok = true
    level_z += (drone.pos.z - level_z) * (1 - math.exp(-math.max(0, dt) / (if #up > 0 then LEVEL else FIND)))
    for _, m in up do m.pos = V(m.pos.x, m.pos.y, level_z + m.over) end
end

local function forget(m)
    m.thing:remove()
    for i = 1, 4 do Look.dark(4 * m.slot - 4 + i) end
    table.insert(free_slot, m.slot)
end

function Machines.update(dt)
    local t, on = time.now, Machines.on
    while wrecks[1] and (t - wrecks[1].gone > GONE or #wrecks > MOST_UP) do forget(table.remove(wrecks, 1)) end
    keep_level(dt)
    if halted then return end
    -- Their shots that arrive.
    for i = #shots, 1, -1 do
        if t >= shots[i].t + FLIES then
            local kind = shots[i].kind
            table.remove(shots, i)
            on.struck(kind)
            if halted then return end
        end
    end
    -- The squad that was sent: after its wait, and not while the quad is too far out.
    if waiting and t >= next_t and not field.far then
        waiting = false
        on.wave()
    end
    if not waiting and queue[head] and #up < how.at_once and t >= next_t and not field.far then
        next_t = t + (if raise(t) then 0.8 elseif Machines.no_room then 2 else 0.5)
    end

    local aiming = 0
    for _, m in up do if m.aims then aiming += 1 end end
    for _, m in up do
        local d = flat(drone.pos, m.pos)
        if d >= TOO_NEAR * k and d <= LOST * k then
            if m.away then m.away = nil; m.thing:stop() end
        elseif not m.away then
            m.away = t
            if m.aims then aiming -= 1 end
            m.aims = nil
            m.thing:play("go")
        elseif t - m.away > GOES then                   -- gone, and up elsewhere as it was
            local at = if field.far then nil else place(m.kind ~= "scout", m)
            if at then
                m.pos, m.over, m.born, m.away = at, at.z - level_z, t, nil
                m.next = rest(t + COMES)
                m.thing:play("come")
            end
        end
        if m.away then continue end
        if m.aims and t - m.aims >= how.aim then
            if #shots < MOST_UP then table.insert(shots, { from = m.pos, t = t, kind = m.kind }) end
            m.aims, m.next = nil, rest(t)
            aiming -= 1
        elseif not m.aims and t >= m.next and t >= aim_t and aiming < how.aiming then
            m.aims = t
            aim_t = t + how.gap
            aiming += 1
            on.aim(m.kind)
        end
    end
end

---- How they look

-- Where it hangs, swaying a little: less than what can be hit is wide.
local function stand(m, t)
    local age, slow = math.max(0, t - m.born), if m.kind == "scout" then 1 else 0.5
    local at = m.pos - V(0, 0, 0.025 * k * math.sin(1.7 * slow * age + m.side))
    local to = Camera.eye - at
    local facing, pitch = Camera.turned(to, V(0, 0, 1))
    m.thing.facing = facing + math.deg(slow * m.side * 0.45 * math.sin(0.8 * age * slow + 1))
    m.thing.pitch = pitch - math.deg(0.08 * math.sin(1.1 * age))
    m.thing.roll = -math.deg(slow * m.side * (0.12 + 0.2 * math.sin(0.9 * age)))
    local d = math.max(0.1, vector.magnitude(to))
    return at, to / d, d
end

local function draw_wreck(m, t)
    local at, to = stand(m, t)
    local g = (t - m.gone) / GONE
    m.thing.pos = at - V(0, 0, 0.7 * g * g * m.size)
    m.thing.alpha = 1 - Look.ease((g - 0.15) / 0.65)
    m.thing.values = { eye = to, key = Look.key(to), hot = math.max(0, 0.8 - 4 * g) }
    local f, r, i = math.max(0, 1 - g * 2.2), RADIUS[m.kind] * k, 4 * m.slot - 4
    Look.light(i + 1, at, r * (2.2 + 3 * g), Look.ORANGE, 0.85 * f, 0.4 * m.size)
    Look.light(i + 2, at, r * (1.0 + 1.4 * g), Look.HOT, 0.95 * f * f, 0.42 * m.size)
    Look.dark(i + 3)
    Look.dark(i + 4)
end

local ringed = 0
local function draw_machine(m, t)
    local at, to, d = stand(m, t)
    local thing, size, r, scout = m.thing, m.size, RADIUS[m.kind] * k, m.kind == "scout"
    local come = if m.away then 1 - math.min(1, (t - m.away) / GOES) else (t - m.born) / COMES
    local alpha = Look.ease(come * 3) * math.clamp((d - 0.462 * k) / (0.672 * k), 0, 1)     -- (come very near, it is seen through)
    local hot = math.max(0, 0.22 - (t - m.hit) * 2)
    thing.pos, thing.alpha = at, alpha
    if come < 1 then
        if thing.material ~= Look.coming then thing.material = Look.coming end
        thing.values = { eye = to, key = Look.key(to), from = (come * 2.4 - 0.8) * size, soft = 0.5 * size }
    else
        if thing.material ~= Look.armour then thing.material = Look.armour end
        thing.values = { eye = to, key = Look.key(to), hot = hot }
    end
    -- Its jet, its eye, and the light it comes up in.
    local charge = if m.aims then math.clamp((t - m.aims) / how.aim, 0, 1) else 0
    local i, er = 4 * m.slot - 4, (if scout then 0.036 else 0.062) * size
    local eye = at + thing.forward * ((if scout then 0.19 else 0.33) * size)
    if scout then Look.light(i + 1, at - thing.forward * (0.30 * size), 0.16 * size, Look.JET, 0.6 * alpha)
    else Look.light(i + 1, at - thing.above * (0.39 * size), 0.15 * size, Look.JET, 0.55 * alpha) end
    Look.light(i + 2, eye, er * (3.8 + 3 * charge), Look.RED, 0.60 * alpha, 0.02 * size)
    Look.light(i + 3, eye, er * (1.6 + 1.6 * charge), Look.HOT, (0.45 + 0.5 * charge) * alpha, 0.04 * size)
    if come < 1 then Look.light(i + 4, at, r * 2.4, Look.JET, 0.5 * math.sin(math.pi * math.clamp(come, 0, 1)), 0.45 * size)
    else Look.dark(i + 4) end

    -- What stands round it in the picture lies in a plane before it, and is as large there as at its place.
    local by = 0.62 * size
    local far = 1 - by / d
    local px = d / Camera.lens
    if m.aims then                                      -- it takes aim: a ring that closes on it, until it fires
        ringed += 1
        local ring = rings[ringed]
        ring.ink:clear()
        for j = 0, 3 do ring.ink:arc(0, 0, r * (1.25 + 1.9 * (1 - charge)) * far, 90 * j + 12, 90 * j + 78, 3.5 * px * far, Look.RED) end
        ring.ink:done()
        ring.thing.pos, ring.thing.alpha = at + to * by, 0.35 + 0.6 * charge
        Camera.turn(ring.thing, -to, Camera.up)
    end
    if m == aimed then                                  -- in the sight: held in four corners, and what is left of it
        local q, w, o = math.max(r * 1.35, 34 * px) * far, 3 * px * far, px * far
        local l = q * 0.38
        holds:clear()
        for a = -1, 1, 2 do
            for b = -1, 1, 2 do
                holds:stroke(a * (q + w / 2), b * q, a * (q - l), b * q, w, Look.ORANGE)
                holds:stroke(a * q, b * q, a * q, b * (q - l), w, Look.ORANGE)
            end
        end
        local part = math.clamp(m.hp / health[m.kind], 0, 1)
        holds:rect(-q * 0.7 - o, -q - 16 * o, q * 1.4 + 2 * o, 8 * o, Look.GROUND)
        holds:rect(-q * 0.7, -q - 15 * o, math.max(0.01 * q, q * 1.4 * part), 6 * o, Look.ORANGE, 2 * o)
        holds:done()
        hold.pos, hold.alpha = at + to * (by + 0.02 * k), 0.95
        Camera.turn(hold, -to, Camera.up)
    end
end

-- At the picture's edge, towards something out of it.
local function point(arrow, at, large, nearest)
    local to = Camera.own(at - Camera.eye)
    local x, y = to.x, -to.z
    local l = math.sqrt(x * x + y * y)
    if l < 1e-6 then x, y = 0, -1 else x, y = x / l, y / l end
    local s = math.min(if math.abs(x) > 1e-6 then (Camera.half_w - 70) / math.abs(x) else 1e9, if math.abs(y) > 1e-6 then (Camera.half_h - 70) / math.abs(y) else 1e9)
    local ray = Camera.at(x * s, y * s, 1)
    arrow.pos, arrow.alpha, arrow.size = ray * nearest, 1, large * nearest / Camera.lens
    -- (upright along the way it points, across the picture there)
    Camera.turn(arrow, ray, Camera.at(x * (s + 20), y * (s + 20), 1) - ray)
end

-- nearest: how far off what lies on the picture is drawn, metres.
function Machines.draw(nearest)
    local t = time.now
    ringed = 0
    hold.alpha = 0
    for _, m in wrecks do draw_wreck(m, t) end
    for _, m in up do draw_machine(m, t) end
    for i = ringed + 1, MOST_UP do rings[i].thing.alpha = 0 end

    for i = 1, MOST_UP do                               -- their shots: a red light with a tail, to just before the pilot
        local s = shots[i]
        for j = 0, 3 do
            local n = 32 + 5 * (i - 1) + j + 1
            if s then
                local g, off = math.clamp((t - s.t) / FLIES, 0, 1), s.from - Camera.eye
                local to = Camera.eye + off * (0.5 * NEAR * k / math.max(0.1, vector.magnitude(off))) - V(0, 0, 0.12 * k)
                local p = s.from + (to - s.from) * math.max(0, g - 0.07 * j)
                Look.light(n, p, 0.16 * k * (1 - 0.18 * j), Look.RED, 0.8 - 0.18 * j)
                if j == 0 then Look.light(n + 4, p, 0.07 * k, Look.HOT, 1, 0.02 * k) end
            else
                Look.dark(n)
                if j == 0 then Look.dark(n + 4) end
            end
        end
    end

    -- One out of the picture that takes aim: which way. With none in it, the nearest.
    local near, any, red = nil, false, 0
    for _, m in up do
        local seen = Camera.sees(m.pos, 40)
        any = any or seen
        if m.aims and not seen then
            red += 1
            point(arrows[red], m.pos, 52, nearest)
        end
        if not near or vector.magnitude(m.pos - Camera.eye) < vector.magnitude(near.pos - Camera.eye) then near = m end
    end
    for i = red + 1, MOST_UP do arrows[i].alpha = 0 end
    if not any and near and not near.aims then point(arrows[MOST_UP + 1], near.pos, 40, nearest)
    else arrows[MOST_UP + 1].alpha = 0 end
end

return Machines
