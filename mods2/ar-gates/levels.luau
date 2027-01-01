-- A course the goggles make (COURSE: EASY, MEDIUM or HARD), instead of one the pilot recorded: which one, where it
-- stands, and the race on it. maker.luau makes it; here it is given its place, kept (saved.courses), so that the same
-- one stands there the next time, and flown: gates, laps, the time against the best.
--
-- On open ground a number is the same course for everybody, put up ahead of where the pilot stood the first time. In a
-- play area it is made for that area. Either way it is kept by field, and is put up again where it stood.
local maker = require("maker")
local ready = require("open")
local V = vector.create

-- Open ground: the pilot stands at 0, 0 and looks along y.
local OPEN = { V(-75, 12, 0), V(75, 12, 0), V(75, 70, 0), V(45, 100, 0), V(-45, 100, 0), V(-75, 70, 0) }
local OPEN_FAR, OPEN_M = 112, 115                           -- so far its corners are out; and what a ready made course needs with room to spare
local STEPS, FLYING = 12, 10                               -- of the maker's in one picture, on the ground and in the air
local KEEP = 30                                            -- courses kept, the newest
local CLEAR = 9                                            -- metres from where the pilot stands to the way: nearer, it is another one
local MARGIN = 1.5                                         -- metres past a gate's rim that still count: the GPS is not exact
local JUMP_S, FASTEST = 0.3, 80                            -- two pictures farther apart, or a quad faster than this: not one way flown
local LEAST_LAP = 2                                        -- seconds
local BEFORE = 12                                          -- metres before a gate that a pilot who missed it goes back to
local WAIT = 3                                             -- seconds after the take-off in which the field may get its number

local levels = {}
levels.places = {}                                         -- the gates, as course.places has them, with their pitch
levels.next, levels.in_lap, levels.time = 1, false, nil
levels.laps = {}                                           -- the times of this flight
levels.track, levels.from, levels.back, levels.aim = nil, 0, nil, nil
levels.no_room, levels.delta = false, nil

local on = {}                                              -- whom to tell: gate, lap_start, lap
function levels.tell(to) on = to end

local shapes = {}                                          -- made for open ground: { elements }, by level and number
local which = nil                                          -- what is wanted: a text of all it goes by
local course = nil                                         -- the one that stands: { made, at (its 0, 0), heading, kept }
local making = nil                                         -- what the maker is at
local took_off = nil                                       -- { time, at, heading }
local rises, looked = {}, -100

function levels.name() return maker.LEVELS[settings.course].name .. " " .. settings.course_no end

-- ---- where it stands

local function turned(p, h)
    local cs, sn = math.cos(h), math.sin(h)
    return V(p.x * cs + p.y * sn, -p.x * sn + p.y * cs, p.z)
end

-- Built where it stands, over this flight's take-off.
local function build()
    local put = {}
    course.z = field.home.z
    for i, e in course.made do
        local p = turned(V(e.x, e.y, 0), course.heading) + course.at
        put[i] = { kind = e.kind, side = e.side, a = e.a, x = p.x, y = p.y, h = e.h + course.heading, z = e.z + field.home.z }
    end
    local t = maker.build(put, course.level, rises)
    local n = #t.p
    -- The place s metres along the way, round and round, and which way is up on it.
    function t.at(s)
        s %= t.long
        local lo, hi = 1, n + 1
        while hi - lo > 1 do
            local m = (lo + hi) // 2
            if t.s[m] <= s then lo = m else hi = m end
        end
        local j = lo % n + 1
        local len = (if lo < n then t.s[j] else t.long) - t.s[lo]
        local k = if len > 0 then (s - t.s[lo]) / len else 0
        return t.p[lo] + (t.p[j] - t.p[lo]) * k, t.ups[lo]
    end
    t.long += vector.magnitude(t.p[1] - t.p[n])            -- (it is closed)
    levels.track, levels.places = t, t.gates
end

local function same_corners(a, b)
    if (a == nil) ~= (b == nil) then return false end
    if not a then return true end
    if #a ~= #b then return false end
    for i, p in a do
        local d = p - b[i]
        if d.x * d.x + d.y * d.y > 1 then return false end
    end
    return true
end

local function corners(at)
    if not field.bounded or not field.area then return nil end
    local all = {}
    for i, p in field.area do all[i] = V(p.x - at.x, p.y - at.y, 0) end
    return all
end

-- Whether it can be flown from here as it stands: not over the pilot, under the ceiling, in the field.
local function good()
    local home = field.home
    for i = 1, #levels.track.p, 3 do
        local p = levels.track.p[i]
        local d = p - home
        local out = math.sqrt(d.x * d.x + d.y * d.y)
        if out < CLEAR or not field.bounded and out > field.radius then return false end
    end
    for _, g in levels.places do
        if g.pos.z - home.z + g.size / 2 > field.top + 0.5 then return false end
    end
    return true
end

-- Open ground as far as the pilot lets the games go (Distance from the take-off).
local function open_ground()
    if field.radius >= OPEN_M then return OPEN end
    local k, all = (field.radius - 6) / OPEN_FAR, {}
    for i, p in OPEN do all[i] = V(p.x * k, math.max(12, p.y * k), 0) end
    return all
end

local function drop()
    course, levels.track, levels.places, levels.aim = nil, nil, {}, nil
end

local function pack(made)
    local all = {}
    for i, e in made do all[i] = { e.kind, e.side, e.a, e.x, e.y, e.h, e.z } end
    return all
end
local function unpacked(all)
    local made = {}
    for i, e in all do made[i] = { kind = e[1], side = e[2], a = e[3], x = e[4], y = e[5], h = e[6], z = e[7] } end
    return made
end

-- The one kept for this field, if there is one.
local function find()
    if not field.place then return false end
    for _, c in saved.courses or {} do
        if c.place == field.place and c.level == settings.course and c.number == settings.course_no and c.version == maker.VERSION
            and same_corners(c.corners, corners(field.place_at)) then
            course = { level = c.level, made = unpacked(c.made), at = V(c.at.x + field.place_at.x, c.at.y + field.place_at.y, 0), heading = c.heading, kept = true }
            rises = {}
            build()
            if good() then return true end
            drop()
        end
    end
    return false
end

local function keep()
    if not course or course.kept or not field.place then return end
    local all = saved.courses or {}
    table.insert(all, { place = field.place, level = settings.course, number = settings.course_no, version = maker.VERSION, corners = corners(field.place_at),
        at = V(course.at.x - field.place_at.x, course.at.y - field.place_at.y, 0), heading = course.heading, made = pack(course.made) })
    while #all > KEEP do table.remove(all, 1) end
    saved.courses = all
    course.kept = true
end

local function put_up(made, at, heading)
    course = { level = settings.course, made = made, at = V(at.x, at.y, 0), heading = heading }
    rises = {}
    build()
    keep()
end

local function again()                                     -- to before gate 1
    levels.next, levels.in_lap, levels.time, levels.delta = 1, false, nil, nil
    levels.from, levels.back = 0, nil
    levels.fresh = true                                    -- the next lap is the first since then
end

-- One that is wanted is found, or made a little further. Whether it stands.
local function there()
    if not field.home then return false end                -- (nothing is known of the place yet)
    local key = `{settings.course} {settings.course_no} {field.bounded} {field.top // 1} {math.min(field.radius, OPEN_M) // 1}`
    if field.bounded then for _, p in field.area or {} do key ..= ` {p.x // 1} {p.y // 1}` end end
    if key ~= which then
        which, making, levels.no_room = key, nil, false
        maker.stop()
        drop()
        again()
        find()
    end
    if course then
        if course.z ~= field.home.z then build() end       -- (its heights are over the take-off)
        return true
    end
    if levels.no_room then return false end

    local key_open = `{settings.course} {settings.course_no} {field.top // 1} {math.min(field.radius, OPEN_M) // 1}`
    local open = shapes[key_open]
    if not open and not field.bounded and field.floor <= 3 and field.radius >= OPEN_M then
        local made, high = ready.get(settings.course, settings.course_no)   -- (ready made, unless the ceiling here is too low for it)
        if made and high <= field.top then
            open = made
            shapes[key_open] = made
        end
    end
    if not field.bounded and open then
        -- Made: put up ahead of where the quad took off, once it is known whether this field has it already.
        if took_off and (field.place or time.now - took_off.time > WAIT) then put_up(open, took_off.at, took_off.heading) end
        return course ~= nil
    end
    if field.bounded and (not field.area or not took_off or not (field.place or time.now - took_off.time > WAIT)) then return false end
    if not making then
        making = { at = field.home }
        maker.begin({ level = settings.course, number = settings.course_no, corners = corners(field.home) or open_ground(), home = V(0, 0, 0), floor = field.floor, top = field.top })
    end
    maker.step(if drone.flying then FLYING else STEPS)
    if not maker.done then return false end
    local at = making.at
    making = nil
    if not maker.ok then levels.no_room = true
    elseif field.bounded then put_up(maker.made, at, 0)
    else shapes[key_open] = maker.made end
    return course ~= nil
end

-- The field has its number: what is kept of it is there again, but not under a pilot in a lap.
function levels.field()
    if settings.course == 0 or not field.home or levels.in_lap or course and course.kept then return end
    local had = course
    course = nil
    if find() then again() return end
    course = had
    if course then build() keep() end
end

-- Ground that turns out to be higher than the take-off lifts what stands over it, an element at a time, while the
-- quad is well away from it.
local function lift()
    if time.now - looked < 0.5 then return end
    looked = time.now
    local more = {}
    for i, g in levels.places do
        local d = g.pos - drone.pos
        if d.x * d.x + d.y * d.y < 30 * 30 then more[g.of] = -1 end
        if more[g.of] == -1 then continue end
        local short = field.ground(g.pos) + levels.track.low[g.of] - (g.pos.z - field.home.z)
        more[g.of] = math.max(more[g.of] or 0, short)
    end
    local other = false
    for i, m in more do
        if m > 0.5 then
            local high = 0
            for _, g in levels.places do if g.of == i then high = math.max(high, g.pos.z - field.home.z + g.size / 2) end end
            m = math.min(m, field.top - high)
            if m > 0.5 then rises[i], other = (rises[i] or 0) + m, true end
        end
    end
    if other then build() end
end

-- ---- the race

local was, was_at = nil, 0
local splits, best_splits, splits_of = {}, {}, nil

-- Where a step from a to b goes through a gate, from its front: how much of the step. nil: it does not.
local function through(g, a, b)
    local da, db = vector.dot(a - g.pos, g.on), vector.dot(b - g.pos, g.on)
    if da >= 0 or db < 0 then return nil end
    local k = da / (da - db)
    if vector.magnitude(a + (b - a) * k - g.pos) > g.size / 2 + MARGIN then return nil end
    return k
end

-- When the best lap was at each gate: flown again through them.
local function split(best)
    splits_of, best_splits = best, {}
    if not best then return end
    local n = 2
    for i = 2, #best.p do
        local g = levels.places[n]
        if not g then return end
        local k = through(g, best.p[i - 1], best.p[i])
        if k then
            best_splits[n] = best.t[i - 1] + (best.t[i] - best.t[i - 1]) * k
            n += 1
        end
    end
end

local function step(best, best_time)
    local here, now = drone.pos, time.now
    local a, dt = was, now - was_at
    was, was_at = here, now
    if best ~= splits_of then split(best) end
    if a and dt > 0 and dt <= JUMP_S and vector.magnitude(here - a) <= FASTEST * dt + 2 then
        local n = levels.next
        local k = through(levels.places[n], a, here)
        local at = k and now - dt * (1 - k)
        if k and n == 1 and levels.in_lap and at - levels.began < LEAST_LAP then k = nil end
        if k then
            levels.next = n % #levels.places + 1
            levels.back = nil
            if n == 1 then
                if levels.in_lap then
                    local took = at - levels.began
                    table.insert(levels.laps, took)
                    levels.delta = best_time and took - best_time
                    on.lap({ time = took, best = not best_time or took < best_time, before = best_time })
                end
                local first = levels.fresh
                levels.fresh = false
                levels.began, levels.in_lap = at, true
                on.lap_start(first)
            else
                if best_splits[n] and levels.in_lap then levels.delta = at - levels.began - best_splits[n] end
                on.gate(n)
            end
        end
    end
    levels.time = if levels.in_lap then now - levels.began else nil
end

-- Where along its way the quad is, and where it is to fly to: on along the way, or, the gate missed, back to before it.
local function follow()
    local t, me = levels.track, drone.pos
    local g = levels.places[levels.next]
    local last = levels.places[(levels.next - 2) % #levels.places + 1]
    local gone = (g.s - last.s) % t.long                   -- metres from the last gate to the next
    if levels.fresh and levels.next == 1 then gone = math.min(gone, 25) end
    local start = g.s - gone
    if levels.of ~= g then
        levels.of, levels.from = g, start
        levels.back = if levels.fresh then g.s - BEFORE else nil
    end
    local function nearest(a, b, by)
        local least, at = math.huge, a
        for s = a, b, by do
            local d = vector.magnitude(t.at(s) - me)
            if d < least then least, at = d, s end
        end
        return at, least
    end
    if levels.back then
        -- (straight before it, or nearly: on again)
        local d = me - g.pos
        local before = -vector.dot(d, g.on)
        if vector.magnitude(t.at(levels.back) - me) < 5 or before > 3 and before < BEFORE + 6 and vector.magnitude(d + g.on * before) < 0.35 * before then
            levels.back = nil
            levels.from = nearest(math.max(start, g.s - 20), g.s, 1)
        end
    end
    if not levels.back then
        local at, off = nearest(math.max(start, levels.from - 3), math.min(g.s, levels.from + 12), 0.75)
        if off > 12 then at, off = nearest(start, g.s, 2) end
        levels.from = at
        local past = vector.dot(me - g.pos, g.on)
        if off > 25 or past > 2 and past < 30 and at > g.s - 2 then levels.back = g.s - BEFORE end
    end
    levels.aim = t.at(if levels.back then levels.back else math.min(levels.from + 3 + 0.35 * math.min(20, drone.speed), g.s + 6))
end

-- ---- in every picture

function levels.start()
    if took_off then                                       -- (Down, in the air: the flight goes on, and its laps with it)
        was = nil
        again()
        return
    end
    took_off = { time = time.now, at = field.home, heading = math.rad(drone.heading) }
    was = nil
    levels.laps = {}
    levels.no_room = false                                 -- (there may be some from here)
    again()
    if course and settings.course > 0 then
        -- (another take-off: from another height, and it may be from right under it)
        rises = {}
        build()
        if not good() then drop() find() end
    end
end

function levels.land()
    took_off = nil
    again()
end

-- best, best_time: the best lap there is of it. Whether there is a course.
function levels.update(best, best_time)
    if not there() then return false end
    if drone.flying then
        lift()
        step(best, best_time)
    else levels.time = nil end
    follow()
    return true
end

-- What the next gate is part of, and what comes after it when that is something else: a figure is to be known a gate before.
function levels.ahead()
    local g = levels.places[levels.next]
    local after = levels.places[levels.next % #levels.places + 1]
    local what = levels.track.names[g.of]
    if after.of ~= g.of then what ..= ", THEN " .. levels.track.names[after.of] end
    return what, vector.magnitude(g.pos - drone.pos)
end

return levels
