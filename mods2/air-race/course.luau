-- Where the gates go, and what the quad did with them. It draws nothing (hoops.luau and signs.luau do) and gives no
-- points (main.luau does).
--
-- A gate hangs somewhere along a line that turns after each one to the side the gate has the quad banked to: a bank is
-- the way into the next turn. They are so many seconds of flying apart, not metres. The line always stays where it can
-- go on from; in a play area with no room ahead it turns round, and rather than close together there are fewer up.
--
-- Headings are radians here, 0 north, clockwise. Heights are over the take-off.
local area = require("area")
local V = vector.create
local sin, cos, pi, abs, max, min, rad, deg = math.sin, math.cos, math.pi, math.abs, math.max, math.min, math.rad, math.deg

local course = {}

local RADIUS = 3                    -- m, a gate's
local MARGIN, MARGIN_BACKWARD = 1.5, 3   -- a pass counts so far past its edge: where the quad is is not known to a hair, and backward the gate is out of sight
local LOW, LOW_OVER, LOW_90 = 10, 15, 5  -- m, the least under a gate; under one flown upside down; and with less than the last none asks for 90 degrees
local HOME = 15                     -- m from the take-off, where the pilot stands
local FIRST = 45                    -- m from the quad to the first
local EDGE, TIGHT = RADIUS + area.FENCE, 8   -- in a play area: a gate from its edge, the tightest turn there is
local SLOW, FAST = 8, 14            -- m/s, the speeds a gap is reckoned with
local LIFT = 25                     -- m: nearer than this a gate stays where it is
local UPRIGHT = 55                  -- degrees: backward, leaned over farther than this it is not flying, but flipping, through
local FULL_BACKWARD = 20

local HARD = { bank90 = true, upside_down = true, backward = true }
-- About how far the course turns after a gate, and at most how far to one it is to be lined up for.
local TURN_AFTER = { bank90 = rad(60), bank45 = rad(35), level = rad(12), upside_down = rad(5), backward = rad(5) }
local TURN_BEFORE = { upside_down = rad(15), backward = rad(15) }

-- What main.luau sets.
course.ahead = 3                    -- up at a time
course.gap, course.gap_more = 8, 0  -- seconds from one to the next; more to or from a hard one
course.spread = 1                   -- times that
course.late = 30                    -- seconds to the first

local up = {}                       -- the gates there are, the first is the next: { pos, h, heading, move, side, on, normal, right }
course.up = up
course.done = 0                     -- gates done with
course.no_room = false              -- the play area is too small for them
course.held, course.off = nil, nil  -- how the quad is held now, for the next one

local plan = {}
local from = nil                    -- the last put up: the line goes on from it
local due, retry = 0, -math.huge
local speed = 10                    -- m/s along the ground, eased over 3 s
local was, was_at = nil, 0          -- the quad in the last picture: { pos, nose, right, up }

local function along(h) return V(sin(h), cos(h), 0) end
local function across(h) return V(cos(h), -sin(h), 0) end
local function wrap(a) return (a + pi) % (2 * pi) - pi end
local function wrap180(a) return (a + 180) % 360 - 180 end
local function flat(a, b) local x, y = a.x - b.x, a.y - b.y; return math.sqrt(x * x + y * y) end
local function way(a, b) return math.atan2(b.x - a.x, b.y - a.y) end
local function out(p) return flat(p, field.home) end
local function lerp(a, b, k) return a + (b - a) * k end
local function at_height(p, h) return V(p.x, p.y, field.home.z + h) end

-- ---- where the quad has flown: columns of 8 m, with the lowest and the highest it was there

local low, high = {}, {}
local function cell(p) return math.floor(p.x / 8) * 4096 + math.floor(p.y / 8) end
local function flown(p) return low[cell(p)] ~= nil end

-- ---- where a gate may be

local function inside(p, m)
    if field.bounded then return area.at_least(p, m + area.FENCE) end
    return out(p) <= field.radius - m
end

local function turn_radius()
    if field.bounded then return min(30, max(TIGHT, (area.widest() - EDGE) * 0.4)) end
    return min(30, (field.radius - 10) / 2.5)
end

-- Whether the tightest turn to one side (1: right) from p stays in the field all the way round.
local function fits(p, h, side)
    local r = turn_radius()
    local c = p + across(h) * (r * side)
    if field.bounded then return area.at_least(c, r + EDGE - 1e-4) end
    return out(c) + r <= field.radius - RADIUS - 1
end

-- The least under a gate, over the ground there.
local function lowest(rise, move)
    return max(field.floor, min(if move == "upside_down" then LOW_OVER else LOW, field.top - rise - 2 * RADIUS - 4))
end
-- A height for the middle of one: never lower than the goggles' floor, and under the top.
local function height(h, rise)
    local lo = rise + field.floor + RADIUS
    return min(max(lo, field.top - RADIUS), max(lo, h))
end

-- What a gate asks for, as it can be flown there; to the side the line can go on to.
local function fit(g, rise)
    local level_only = drone.angle_mode     -- (Betaflight holds it level. The goggles do not tell a script yet)
    if g.move == "bank90" and (level_only or lowest(rise, g.move) < LOW_90) then g.move = "bank45" end
    if g.move == "upside_down" and (level_only or lowest(rise, g.move) < LOW_OVER) then g.move = "bank45" end
    if g.move ~= "bank45" and g.move ~= "bank90" then g.side = 0
    elseif g.side == 0 then
        local right, left = fits(g.pos, g.heading, 1), fits(g.pos, g.heading, -1)
        g.side = if right and left then (if rng.unit() < 0.5 then 1 else -1) elseif right then 1 else -1
    end
end

-- ---- the line

-- From a place on: a turn of a (right more than 0) over the first part of the way, the rest straight. Its end, the
-- heading there, and four places along it.
local function leg(p, h, a, gap, tightest, part)
    local turn = abs(a)
    local on = {}
    if turn < 1e-3 then
        for i = 1, 4 do on[i] = p + along(h) * (gap * i / 5) end
        return p + along(h) * gap, h, on
    end
    local r, side = max(tightest, part * gap / turn), if a > 0 then 1 else -1
    local mid = p + across(h) * (r * side)
    for i = 1, 3 do on[i] = mid - across(h + a * i / 3) * (r * side) end
    local to = on[3] + along(h + a) * max(6, gap - r * turn)
    on[4] = lerp(on[3], to, 0.5)
    return to, h + a, on
end

-- How near the straight from a to b comes to c, along the ground.
local function off_line(a, b, c)
    local dx, dy = b.x - a.x, b.y - a.y
    local l = dx * dx + dy * dy
    local k = if l > 0 then min(1, max(0, ((c.x - a.x) * dx + (c.y - a.y) * dy) / l)) else 0
    local x, y = a.x + dx * k - c.x, a.y + dy * k - c.y
    return math.sqrt(x * x + y * y)
end

-- Clear of those up, and of the way through them.
local function apart(c, gap)
    -- (the last put up is where the way to it starts: that turns, so it may be nearer as the crow flies)
    for i = 1, #up - 1 do if flat(up[i].pos, c) < 0.75 * gap then return false end end
    if #up > 0 and flat(drone.pos, c) < 0.5 * gap then return false end      -- nor where the quad is
    local a = drone.pos
    for _, g in up do
        for j = 1, 5 do
            local b = if j < 5 then g.on[j] else g.pos
            if off_line(a, b, c) < 4 * RADIUS then return false end
            a = b
        end
    end
    return true
end

local function put_up(c, heading, gap, on)
    if not fits(c, heading, 1) and not fits(c, heading, -1) then return false end
    local g = { pos = c, heading = heading, move = plan[course.done + #up + 1], side = 0, on = on, normal = along(heading), right = across(heading) }
    if not on then
        g.on = {}
        for i = 1, 4 do g.on[i] = lerp(from.pos, c, i / 5) end
    end
    local rise = field.ground(c)
    fit(g, rise)
    -- (a little lower after one that costs height)
    local h0 = from.h - (if from.move == "bank90" then 1.5 elseif from.move == "upside_down" then 6 else 0)
    local h = h0 + rng.range(-3, 3)
    local k = cell(c)
    if low[k] then h = rng.range(low[k], high[k]) end
    if from.move == "upside_down" then h = min(h, h0 + 2) end
    h = min(h0 + 0.1 * gap, max(h0 - 0.1 * gap, h))
    g.h = height(max(h, rise + lowest(rise, g.move) + RADIUS), rise)
    g.pos = at_height(c, g.h)
    table.insert(up, g)
    from = g
    return true
end

-- One gate more. False: no room for one now.
local function grow()
    if #up >= course.ahead or course.done + #up >= #plan then return false end
    local r = turn_radius()
    local move = plan[course.done + #up + 1]
    local secs = course.gap + (if HARD[from.move] or HARD[move] then course.gap_more else 0)
    local full = min(FAST, max(SLOW, speed)) * secs * course.spread
    if not field.bounded then full = min(full, 0.9 * field.radius) end
    local line_up, part = TURN_BEFORE[move] or pi, if HARD[move] then 0.45 else 0.6
    -- The third goes up only with all of the gap, the second with nearly; the one to fly to now has to be somewhere.
    local least = if #up == 0 then 0.35 elseif #up == 1 then 0.85 else 1
    local best, to, to_h, to_on, m = -math.huge, nil, 0, nil, 0
    local k = 1
    while k > least - 0.01 and not to do
        local gap = k * full
        for i = 0, 63 do
            -- To the side of the bank, as far as such a bank turns; where there is no room for that, farther round, or back.
            local easy = i < 24
            if not easy and to then break end
            local own = if from.side ~= 0 then from.side elseif rng.unit() < 0.5 then 1 else -1
            local side = if i < 44 then own else -own
            local a = if easy then min(line_up, TURN_AFTER[from.move] * rng.range(0.7, 1.3)) else rng.range(rad(10), rad(200))
            local g = gap * rng.range(1, 1.15)
            local p, h, on = leg(from.pos, from.heading, a * side, g, r, part)
            local straight = flat(p, from.pos)
            -- (never beside the last, nor facing away)
            local ok = inside(p, RADIUS) and out(p) >= HOME and apart(p, gap) and straight >= 0.5 * gap and vector.dot(p - from.pos, along(h)) >= 10
            if ok then for _, o in on do ok = ok and inside(o, 0) end end
            if ok and (fits(p, h, 1) or fits(p, h, -1)) then
                local q = (if flown(p) then 1 else 0) + rng.unit() + (if easy then 0 else 2 * min(1, straight / gap))
                if q > best then best, to, to_h, to_on, m = q, p, h, on, g end
            end
        end
        k -= 0.05
    end
    -- Round the turn that is known to have the room, as far as it goes.
    if not to and #up == 0 then
        for n = 0, 1 do
            local side = (if from.side ~= 0 then from.side else 1) * (if n > 0 then -1 else 1)
            if not to and fits(from.pos, from.heading, side) then
                local s = min(full, pi * r)
                while s > 14 and not to do
                    local h1 = from.heading + s / r * side
                    local p = from.pos + (across(from.heading) - across(h1)) * (r * side)
                    if out(p) >= HOME and vector.dot(p - from.pos, along(h1)) >= 3 then to, to_h, m = p, h1, s end
                    s -= 2
                end
            end
        end
    end
    return to ~= nil and put_up(to, wrap(to_h), m, to_on)
end

-- ---- what the game does with it

function course.begin(moves)        -- a new course: whatever is up comes down
    plan = table.clone(moves)
    table.clear(up)
    course.done, course.held, course.off, course.no_room = 0, nil, nil, false
    retry = -math.huge
end

function course.due(secs) due = time.now + secs end

function course.take_down()         -- none are up; those that were are still to come
    table.clear(up)
    course.held, course.off = nil, nil
end

function course.drop()              -- the first is done with
    table.remove(up, 1)
    course.done += 1
end

function course.grow() while grow() do end end

-- The first few, from where the quad is. False: no room for them now.
function course.lay()
    table.clear(up)
    course.due(course.late)
    course.no_room = false
    retry = -math.huge
    if field.far then return false end
    local spots = nil
    if field.bounded then
        spots = if area.widest() >= EDGE + TIGHT then area.spots(EDGE, HOME, 60) else {}
        if #spots == 0 then course.no_room = true return false end
    end
    local me, ahead = drone.pos, rad(drone.course)
    for try = 0, 5 do
        local best, at, heading = -math.huge, nil, 0
        for i = 1, 60 do
            local c
            if spots then
                c = spots[i]
                if not c then break end
            else
                c = me + along(ahead + rng.range(-1, 1) * (if try < 2 then rad(40) else pi)) * rng.range(FIRST - 10, FIRST + 10)
                if not inside(c, RADIUS) or out(c) < HOME then continue end
            end
            local d = flat(c, me)
            if d < (if try < 3 then 25 else 15) then continue end
            local h = way(me, c) + rng.range(-1, 1) * (if try < 4 then rad(15) else pi)
            if not fits(c, h, 1) and not fits(c, h, -1) then continue end
            local q = (if flown(c) then 1 else 0) + (if not spots or area.clear(me, c) then 1.5 else 0) + rng.unit() - abs(wrap(way(me, c) - ahead))
                - max(0, FIRST - 10 - d) / 15 - max(0, d - FIRST - 10) / 30
            if q > best then best, at, heading = q, c, h end
        end
        if at then
            from = { pos = me, h = drone.height, heading = 0, move = "level", side = 0 }
            if put_up(at, wrap(heading), 40) then break end
        end
    end
    course.no_room = field.bounded and #up == 0
    course.grow()
    return #up > 0
end

-- ---- how the quad is held

-- Degrees a gate asks for: of bank, or of the nose from the way it flies. Right is more than 0.
function course.ask(g)
    return if g.move == "level" then 0 elseif g.move == "bank45" then 45 * g.side elseif g.move == "bank90" then 90 * g.side else 180
end

-- How a quad so held (body: nose, right, up) and flying that way is held, for what a gate asks: the angle it asks about,
-- and how far off that is, under 0 short of it. nil: there is no such angle, and it is not held so at all.
function course.held_as(g, body, dir)
    local h = math.atan2(dir.x, dir.y)
    local f, s = along(h), across(h)
    if g.move == "backward" then
        local nose = body.nose
        if nose.x * nose.x + nose.y * nose.y < 0.04 then return nil, nil end       -- straight up or down
        local a = wrap180(deg(math.atan2(nose.x, nose.y) - h))
        local off = abs(a) - 180
        -- Leaned over too far: as far off as that is over, whichever is the worse.
        local over = deg(math.acos(max(-1, min(1, body.up.z)))) - UPRIGHT + FULL_BACKWARD
        if over > FULL_BACKWARD and over > abs(off) then off = if off < 0 then -over else over end
        return a, off
    end
    if g.move == "upside_down" then
        -- Which way is up as seen along the way it flies: a half flip gets there as well as a half roll.
        local side = vector.dot(body.up, s)
        if side * side + body.up.z * body.up.z < 0.09 then return nil, nil end
        local a = deg(math.atan2(side, body.up.z))
        return a, abs(a) - 180
    end
    -- Its attitude's twist about that way: with the nose there it is the roll, however far it is up or down.
    if (1 + vector.dot(body.nose, f)) / 2 < 0.1225 then return nil, nil end        -- (turned about 140 degrees away from it, or more)
    local a = deg(math.atan2(vector.dot(body.up, s) - body.right.z, vector.dot(body.right, s) + body.up.z))
    return a, wrap180(a - course.ask(g)) * (if g.side ~= 0 then g.side else 1)
end

-- What a bank is counted about: the way it is flown, however askew that is to the gate; barely moving, or away from it, the way the gate faces.
local function dir_at(g)
    local v = drone.vel
    return if v.x * v.x + v.y * v.y > 9 and vector.dot(v, g.normal) > 0 then v else g.normal
end

local function body_between(a, b, k)
    local nose = vector.normalize(lerp(a.nose, b.nose, k))
    local up = lerp(a.up, b.up, k)
    up = vector.normalize(up - nose * vector.dot(up, nose))
    return { nose = nose, right = vector.cross(nose, up), up = up }
end

-- ---- in every picture

local now, before = nil, nil         -- the quad in this picture, and in the one before (nil: that is long ago)

-- First of all: where the quad is, how fast, where it has been.
function course.look(dt)
    area.look()
    before = if was and time.now - was_at <= dt + 1e-3 then was else nil
    now = { pos = drone.pos, nose = drone.nose, right = drone.right, up = drone.up }
    was, was_at = now, time.now
    speed += (drone.ground_speed - speed) * min(1, dt / 3)
    local k, h = cell(drone.pos), min(250, max(0, math.floor(drone.height)))
    low[k], high[k] = min(low[k] or h, h), max(high[k] or h, h)
end

-- The ground is known only so far about the quad, and gates go up farther off than that: one that turns out to hang low
-- over it goes up as far as it should have been, while there is still the way to climb.
function course.lift()
    for _, g in up do
        if flat(g.pos, drone.pos) >= LIFT then
            local rise = field.ground(g.pos)
            if rise > 0 then
                fit(g, rise)
                if g.h - RADIUS - rise - lowest(rise, g.move) < -0.5 then
                    g.h = max(g.h, height(rise + lowest(rise, g.move) + RADIUS, rise))
                    g.pos = at_height(g.pos, g.h)
                end
            end
        end
    end
end

-- How wide its opening counts past its edge.
function course.margin(g) return if g.move == "backward" then MARGIN_BACKWARD else MARGIN end

-- mode.pass of gate g at that place: which it is, how far off what it asks, the angle it was held at (nil: at none such),
-- and when. nil: it does not count (flown through from behind, or neither the first nor the one after it).
function course.flown(g, how)
    local i = table.find(up, g)
    if not i or i > 2 or not how.front or not now then return nil end
    local k = 1
    if before then
        local whole = vector.magnitude(now.pos - before.pos)
        if whole > 1e-6 then k = min(1, vector.magnitude(how.pos - before.pos) / whole) end
    end
    local held, off = course.held_as(g, if before then body_between(before, now, k) else now, dir_at(g))
    return i, off or 180, held, time.now - (if before then (1 - k) * time.dt else 0)
end

-- After that, where no gate was flown through in this picture: "miss", "expire" or nil.
function course.left()
    local g = up[1]
    if not g then return nil end
    local d = drone.pos - g.pos
    local past = vector.dot(d, g.normal)
    if past > 2 and past < 25 and vector.magnitude(d) < 40 then return "miss" end
    if time.now > due then return "expire" end
    -- (no room for the one after it before: there may be, the quad farther on)
    if #up < 2 and time.now >= retry then
        retry = time.now + 0.5
        course.grow()
    end
    return nil
end

-- And how the quad is held now, for the next one.
function course.watch()
    if up[1] and now then course.held, course.off = course.held_as(up[1], now, dir_at(up[1])) else course.held, course.off = nil, nil end
end

return course
