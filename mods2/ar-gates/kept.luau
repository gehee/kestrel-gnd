-- The best lap of each course, kept when another game is chosen and when the goggles are turned off: in saved.laps,
-- the newest last, { gates, time, way } each. A course is known again by how its gates stand to its first one, and
-- the way is told from there too: it fits wherever the next flight counts its places from.
local V = vector.create

local COURSES = 20                                         -- the newest; an older one goes
local LETTERS = 170000                                     -- of all the ways (a mod may keep 256 KB)
local POINTS = 600                                         -- of one way: a longer lap has them farther apart
local NEAR = 0.5                                           -- metres a gate may stand off, and it is the same course

local kept = {}

-- How the gates stand, but for their heights: those may go with the ground. nil: too few to know a course by.
function kept.course(places)
    if #places < 2 then return nil end
    local all, from = {}, places[1].pos
    for i, at in places do
        local d = at.pos - from
        all[2 * i - 1], all[2 * i] = math.round(d.x * 100) / 100, math.round(d.y * 100) / 100
    end
    return all
end

local function same(a, b)
    if #a ~= #b then return false end
    for i = 1, #a do
        if math.abs(a[i] - b[i]) > NEAR then return false end
    end
    return true
end

local function find(gates)
    for i, lap in saved.laps or {} do
        if same(lap.gates, gates) then return i, lap end
    end
    return nil
end

-- A lap { t = {}, p = {} } of this course, its first gate at from.
function kept.put(gates, lap, time, from)
    local laps = saved.laps or {}
    local at, had = find(gates)
    if had and had.time <= time then return end
    if at then table.remove(laps, at) end

    -- Hundredths of a second and centimetres, each from the one before.
    local n = #lap.t
    local step = math.max(1, math.ceil((n - 1) / (POINTS - 1)))
    local words, t0, x0, y0, z0 = {}, 0, 0, 0, 0
    for k = 1, n + step - 1, step do
        local i = math.min(k, n)
        local d = (lap.p[i] - from) * 100
        local t, x, y, z = math.round(lap.t[i] * 100), math.round(d.x), math.round(d.y), math.round(d.z)
        table.insert(words, string.format("%d %d %d %d", t - t0, x - x0, y - y0, z - z0))
        t0, x0, y0, z0 = t, x, y, z
    end
    table.insert(laps, { gates = gates, time = time, way = table.concat(words, " ") })

    local letters = 0
    for _, l in laps do letters += #l.way end
    while #laps > 1 and (#laps > COURSES or letters > LETTERS) do letters -= #table.remove(laps, 1).way end
    saved.laps = laps
end

-- And back: the lap and its time; nil: none is kept of this course.
function kept.get(gates, from)
    local _, had = find(gates)
    if not had then return nil end
    local lap, t, x, y, z = { t = {}, p = {} }, 0, 0, 0, 0
    for dt, dx, dy, dz in string.gmatch(had.way, "(%-?%d+) (%-?%d+) (%-?%d+) (%-?%d+)") do
        t, x, y, z = t + tonumber(dt), x + tonumber(dx), y + tonumber(dy), z + tonumber(dz)
        table.insert(lap.t, t / 100)
        table.insert(lap.p, from + V(x, y, z) / 100)
    end
    if #lap.t < 2 then return nil end
    return lap, had.time
end

return kept
