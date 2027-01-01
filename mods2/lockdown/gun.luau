-- The quad's own gun and its sight. Only the heading aims: nose up or down is flying forward or back, so the gun finds the
-- height by itself. It points where the nose does, or (Auto Aim) turns by itself to a machine in the picture; and it fires
-- by itself once the sight is on one, or with the pilot's button. The rules are told with on.shot(at_one) and
-- on.hit(machine, middle).
local V = vector.create
local Camera = require("camera")
local Look = require("look")
local Ink = require("ink")
local Machines = require("machines")
local flat, way, wrap = Machines.flat, Machines.way, Machines.wrap

local Gun = { by_button = false, auto_aim = false }
Gun.on = {}

local ON, CORE = math.rad(2.0), math.rad(1.6)       -- this much beside a machine is still on it; this near to its middle counts double
local STEEP = math.cos(math.rad(50))                -- but it has to be about in the picture
local SWING = math.rad(150)                         -- the gun that aims by itself turns so far in a second
local COMES = 1.1                                   -- a machine that is still coming up cannot be hit

local say = {}                                      -- shots, reload, idle, lock, every: as the rules have them
local shots, health, stowed = 0, 0, false
local on_t, off_t, shot_t, reload_t, hurt_t = 0, 0, -1e9, nil, -1e9
local core, missed, hit_at = false, false, V(0, 0, 0)
-- (where it points outlives a run: the next begins with the sight where it was)
local nose, turn, heading, rise = 0, 0, 0, 0

local on_ink, off_ink, health_ink = Ink.new(0.01), Ink.new(0.01), Ink.new(0.01)      -- (in lines of the picture)
local bolt_ink, core_ink = Ink.new(), Ink.new()
local things = {}
local drawn = ""

function Gun.start(opts)
    say, shots, health, stowed = opts, opts.shots, opts.health, false
    on_t, off_t, shot_t, reload_t, hurt_t = -1, time.now, -1e9, nil, -1e9
    drawn = ""
    local nowhere = { at = V(0, 1, 0) }                 -- (all of it lies on the picture)
    things = {
        gun = scene.add(Look.gun, { place = nowhere, material = Look.armour }),
        on = scene.add(on_ink.mesh, { place = nowhere }),
        off = scene.add(off_ink.mesh, { place = nowhere, alpha = 0.45 }),
        health = scene.add(health_ink.mesh, { place = nowhere }),
        bolt = scene.add(bolt_ink.mesh, { place = nowhere, alpha = 0 }),
        core = scene.add(core_ink.mesh, { place = nowhere, alpha = 0 }),
        hurt = scene.add(Look.hurt, { place = nowhere, alpha = 0 }),
        flash1 = scene.add(Look.glow, { place = nowhere, alpha = 0 }),
        flash2 = scene.add(Look.glow, { place = nowhere, alpha = 0 }),
        flash3 = scene.add(Look.glow, { place = nowhere, alpha = 0 }),
    }
    for _, thing in things do thing.in_view = true end
end

function Gun.set_health(n)
    if n < health then hurt_t = time.now end            -- (red at the picture's edges)
    health = n
end
function Gun.stow() stowed = true; Machines.aim(nil) end

local function can_be_hit(m)
    if time.now < m.born + COMES or m.away or flat(drone.pos, m.pos) < 0.1 then return false end
    local to = m.pos - drone.pos
    return vector.dot(to, drone.forward) >= STEEP * vector.magnitude(to)
end

-- Which way it points now.
local function swing(all, dt)
    local at, most = nose + turn, SWING * math.clamp(dt, 0, 0.1)
    local f = drone.forward
    if f.x * f.x + f.y * f.y > 0.04 then nose = math.atan2(f.x, f.y) end
    -- The one that takes aim, or else the nearest to where it points already: so it stays on one until that is down.
    local best, to = 1e9, 0
    if Gun.auto_aim then
        for _, m in all do
            if can_be_hit(m) then
                local a = wrap(way(drone.pos, m.pos) - at)
                local cost = math.abs(a) + (if m.aims then 0 else 10)
                if cost < best then best, to = cost, a end
            end
        end
    end
    -- Turned over the ground, not against the quad: one that turns away does not take the gun off its machine.
    if best < 1e9 then turn = wrap(at + math.clamp(to, -most, most) - nose)
    elseif math.abs(turn) <= most then turn = 0
    else turn -= math.sign(turn) * most end
    return if turn == 0 then nose else wrap(nose + turn)
end

-- The machine in the line of fire, and how far off its middle that goes, radians. By the heading alone, from where the
-- quad is held to be to where the machine is drawn: a place that drifts moves the two together.
local function in_line(all)
    local on, off = nil, 1e9
    for _, m in all do
        local a = math.abs(wrap(way(drone.pos, m.pos) - heading))
        if a < off and can_be_hit(m) and a <= math.atan(Machines.radius[m.kind] * Machines.scale / flat(drone.pos, m.pos)) + ON then on, off = m, a end
    end
    return on, off
end

function Gun.update(dt)
    local t, all = time.now, if stowed then {} else Machines.targets()
    heading = swing(all, dt)
    if stowed then return end
    if reload_t and t >= reload_t then reload_t, shots = nil, say.shots end
    local on, off = in_line(all)
    if on then
        if Machines.aimed() ~= on then on_t = t end
        off_t = t
    elseif not reload_t and shots < say.shots and t - off_t > say.idle then reload_t = t + say.reload end
    Machines.aim(on)
    -- The sight up or down to it, or back to where the picture's middle is when the quad stands level.
    local want = if on then math.atan2(on.pos.z - drone.pos.z, flat(drone.pos, on.pos)) else Camera.level
    rise += (want - rise) * (1 - math.exp(-dt / 0.06))
    if reload_t or t - shot_t < say.every then return end
    if Gun.by_button then
        if not button.down then return end
    elseif not on or t - on_t < say.lock then return end
    missed = not on
    core = on ~= nil and not Gun.auto_aim and off < CORE    -- (its own aim never counts double)
    shot_t = t
    if on then hit_at = on.pos
    else                                                -- (at nothing: it goes off to where the sight is)
        off_t = t
        hit_at = drone.pos + V(math.sin(heading) * math.cos(rise), math.cos(heading) * math.cos(rise), math.sin(rise)) * (Machines.lost * Machines.scale)
    end
    shots -= 1
    if shots == 0 then reload_t = t + say.reload end
    Gun.on.shot(on ~= nil)
    if on then Gun.on.hit(on, core) end
end

---- How it looks

local R, WIDE = 96, 7                                   -- the sight's arcs, in lines of the picture
-- The sight is made anew only when something of it is another: its shape is in the picture's lines, and size makes them metres.
local function make_sight(on)
    local loaded = if reload_t then math.clamp(1 - (reload_t - time.now) / say.reload, 0, 1) * say.shots else shots
    local lit = math.ceil(loaded)
    local now = `{health} {lit} {reload_t ~= nil} {on}`
    if now == drawn then return end
    drawn = now
    on_ink:clear(); off_ink:clear(); health_ink:clear()
    local tint = if health <= 30 then Look.RED else Look.WHITE
    off_ink:arc(0, 0, R, 0, 0.1, 0.1, Look.QUIET)       -- (never without anything in it)
    health_ink:arc(0, 0, R, 180, 180.1, 0.1, tint)
    for i = 0, 9 do
        local alight = health > i * 10
        local ink = if alight then health_ink else off_ink
        ink:arc(0, 0, R, 216 - i * 7.6, 210.6 - i * 7.6, WIDE, if alight then tint else Look.QUIET)
    end
    for i = 0, say.shots - 1 do
        local alight = i < lit
        local ink = if alight then on_ink else off_ink
        ink:arc(0, 0, R, -36 + i * 3.8, -33.2 + i * 3.8, WIDE, if not alight then Look.QUIET elseif reload_t then Look.ORANGE * 0.6 else Look.ORANGE)
    end
    local c, from = if on then Look.ORANGE else Look.WHITE, (if on then 12 else 17) * math.sqrt(0.5)
    local to = from + 17 * math.sqrt(0.5)
    for a = -1, 1, 2 do
        for b = -1, 1, 2 do on_ink:stroke(a * from, b * from, a * to, b * to, 3, c) end
    end
    on_ink:quad(-3.2, 0, 0, -3.2, 3.2, 0, 0, 3.2, Look.WHITE)
    on_ink:quad(-2.3, -2.3, 2.3, -2.3, 2.3, 2.3, -2.3, 2.3, Look.WHITE, 0.2)
    health_ink:figures(tostring(health), -140, 0, 1, tint)
    on_ink:figures(if reload_t then "--" else tostring(shots), 140, 0, 1, Look.ORANGE)
    on_ink:done(); off_ink:done(); health_ink:done()
end

local function flash(i, at, r, color, alpha)
    local thing = things["flash" .. i]
    thing.pos, thing.size, thing.tint, thing.alpha = at, 2 * r, color, alpha
    Camera.turn(thing, -at, V(0, 0, 1))
end
local function no_bolts()
    for _, k in { "bolt", "core", "flash1", "flash2", "flash3" } do things[k].alpha = 0 end
end

-- Two bolts from its muzzles to where the shot went, for a moment. x, y: that place in the picture.
local function draw_bolts(g, muzzles, nearest)
    local x, y = Camera.find(hit_at)
    if not x then no_bolts() return end
    bolt_ink:clear(); core_ink:clear()
    local f0, f1 = math.max(0, g * 1.3 - 0.3), math.min(1, 0.55 + g)
    local function strip(ink, x0, y0, x1, y1, w0, w1, color, near)
        local dx, dy = x1 - x0, y1 - y0
        local l = math.max(1e-6, math.sqrt(dx * dx + dy * dy))
        local px, py = -dy / l / 2, dx / l / 2
        local steps = 4
        local n = #ink.corners
        for i = 0, steps do                             -- (in pieces: the lens bends it)
            local q = i / steps
            local cx, cy, w = x0 + dx * q, y0 + dy * q, w0 + (w1 - w0) * q
            table.insert(ink.corners, Camera.at(cx + px * w, cy + py * w, near))
            table.insert(ink.corners, Camera.at(cx - px * w, cy - py * w, near))
            table.insert(ink.colors, color)
            table.insert(ink.colors, color)
            if i > 0 then
                local a = n + 2 * i - 1
                for _, v in { a, a + 1, a + 2, a + 1, a + 3, a + 2 } do table.insert(ink.faces, v) end
            end
        end
    end
    for s = 1, 2 do
        local mx, my = Camera.find(Camera.world(muzzles[s]))
        if not mx then no_bolts() return end
        local ex = x + (if s == 1 then -7 else 7)
        local x0, y0, x1, y1 = mx + (ex - mx) * f0, my + (y - my) * f0, mx + (ex - mx) * f1, my + (y - my) * f1
        local thin = 1 - 0.6 * f0
        strip(bolt_ink, x0, y0, x1, y1, 15 * thin, 6, Look.BOLT, nearest)
        strip(core_ink, x0, y0, x1, y1, 5 * thin, 2.2, Look.WHITE, nearest * 0.985)
        flash(s, muzzles[s], 55 * (1 - 0.6 * g) * vector.magnitude(muzzles[s]) / Camera.lens, Look.BOLT, 0.9 * (1 - g))
    end
    bolt_ink:done(); core_ink:done()
    things.bolt.pos, things.core.pos = V(0, 0, 0), V(0, 0, 0)
    things.bolt.alpha, things.core.alpha = 0.75 * (1 - 0.5 * g), 0.95
    if missed then things.flash3.alpha = 0
    else flash(3, Camera.at(x, y, 0.95 * nearest), (if core then 60 else 38) * 0.95 * nearest / Camera.lens, if core then Look.HOT else Look.BOLT, 0.8 * (1 - 0.6 * g)) end
end

-- nearest: how far off what lies on the picture is drawn, metres. All of it is as large in the picture at any distance.
function Gun.draw(nearest)
    local t, AHEAD, UP = time.now, V(0, 1, 0), V(0, 0, 1)
    local aim = Camera.own(V(math.sin(heading) * math.cos(rise), math.cos(heading) * math.cos(rise), math.sin(rise)))
    local since = t - hurt_t
    things.hurt.alpha = if since >= 0 and since < 0.6 then 0.5 * (1 - since / 0.6) else 0
    if things.hurt.alpha > 0 then
        things.hurt.pos, things.hurt.size = V(0, 0, 0), Look.size(Look.hurt, nearest)
        Camera.turn(things.hurt, -AHEAD, UP)
    end
    if stowed then
        for _, k in { "gun", "on", "off", "health" } do things[k].alpha = 0 end
        no_bolts()
        return
    end
    -- The gun: under the picture's lower edge, turned a little to where it points, and thrown back by a shot.
    local far = nearest / 1.7
    local at = Camera.at(0, Camera.half_h * 1.052, 1.7)
    local z = vector.normalize(V(0.35 * aim.x, 1, 0.35 * aim.z + 0.10))
    at -= z * (0.10 * math.max(0, 1 - (t - shot_t) / 0.12))
    local across = vector.normalize(vector.cross(z, UP))
    things.gun.pos, things.gun.size = at * far, Look.size(Look.gun, 1.24 * far)
    Camera.turn(things.gun, -z, UP)
    things.gun.values = { eye = Camera.world(-z) - Camera.eye, key = Look.key(Camera.world(-z) - Camera.eye) }

    local g = (t - shot_t) / 0.10
    if g < 1 then
        local muzzles = {}
        for s = 1, 2 do muzzles[s] = (at + (across * (if s == 1 then -0.075 else 0.075) + z * 0.35) * 1.24) * far end
        draw_bolts(math.clamp(g, 0, 1), muzzles, nearest * 1.1)
    elseif things.bolt.alpha > 0 then
        no_bolts()
    end

    -- The sight, where it points.
    make_sight(Machines.aimed() ~= nil)
    for _, k in { "on", "off", "health" } do
        local thing = things[k]
        thing.pos, thing.size = aim * (nearest * 1.05), nearest * 1.05 / Camera.lens / on_ink.unit
        Camera.turn(thing, aim, UP)
    end
    things.health.alpha = if health <= 30 then 0.6 + 0.4 * math.sin(t * 9) else 0.95
end

return Gun
