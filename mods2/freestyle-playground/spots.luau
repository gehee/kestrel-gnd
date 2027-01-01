-- Where a station may stand: in the field or the pilot's play area, clear of the take-off, and rather where the quad
-- has flown already. The goggles know nothing of trees, wires or people: where the quad has been is all that is known
-- to be open.
local V = vector.create
local spots = {}

local FENCE = 2                                -- metres from anything to the play area's edge, at least
local CELL = 8

---- Where the quad has flown

local flown = {}
local function cell(p) return math.floor(p.x / CELL) * 4096 + math.floor(p.y / CELL) end
function spots.fly(p) flown[cell(p)] = true end

---- The play area

-- Along the ground.
local function apart(a, b) return math.sqrt((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2) end
spots.apart = apart

-- How far p is from the nearest edge; less than 0: it is out of the area.
local function room(p)
    local area = field.area
    local near, inside = math.huge, false
    local b = area[#area]
    for _, a in area do
        local ex, ey, px, py = b.x - a.x, b.y - a.y, p.x - a.x, p.y - a.y
        local k = math.clamp((px * ex + py * ey) / math.max(1e-9, ex * ex + ey * ey), 0, 1)
        near = math.min(near, math.sqrt((px - k * ex) ^ 2 + (py - k * ey) ^ 2))
        if (a.y > p.y) ~= (b.y > p.y) and p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x then inside = not inside end
        b = a
    end
    return if inside then near else -near
end

-- Is the way from a to b clear of every edge?
local function clear(a, b)
    local function side(p, q, r) return (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x) > 0 end
    local d = field.area[#field.area]
    for _, c in field.area do
        if side(a, b, c) ~= side(a, b, d) and side(c, d, a) ~= side(c, d, b) then return false end
        d = c
    end
    return true
end

local known, x0, y0, x1, y1, widest = nil, 0, 0, 0, 0, 0
local function measure()
    if known == field.area then return end
    known = field.area
    x0, y0, x1, y1, widest = math.huge, math.huge, -math.huge, -math.huge, -math.huge
    for _, c in known do
        x0, y0, x1, y1 = math.min(x0, c.x), math.min(y0, c.y), math.max(x1, c.x), math.max(y1, c.y)
    end
    local best = V(x0, y0, 0)
    for i = 0, 20 do
        for j = 0, 20 do
            local p = V(x0 + (x1 - x0) * i / 20, y0 + (y1 - y0) * j / 20, 0)
            local r = room(p)
            if r > widest then widest, best = r, p end
        end
    end
    local step = math.max(x1 - x0, y1 - y0) / 20
    while step > 0.02 do                       -- and the widest place itself, from the best of those on
        local better = false
        for k = 0, 7 do
            local p = best + V(math.cos(k * math.pi / 4), math.sin(k * math.pi / 4), 0) * step
            local r = room(p)
            if r > widest then widest, best, better = r, p, true end
        end
        if not better then step /= 2 end
    end
end

-- Half as wide as the play area is at its widest.
function spots.widest()
    measure()
    return widest
end

function spots.bounded() return field.bounded and field.area ~= nil end

-- Up to 60 places in the play area with so much room to its edges and so far from the take-off.
local function in_area(wide, home_m)
    measure()
    local all = {}
    if wide > widest + 0.1 then return all end
    local function take(p)
        if apart(p, field.home) >= home_m and room(p) >= wide then table.insert(all, p) end
    end
    for _ = 1, 360 do
        take(V(rng.range(x0, x1), rng.range(y0, y1), 0))
        if #all == 60 then break end
    end
    if #all == 0 then                          -- none by luck: looked for all over it
        for i = 1, 39 do
            for j = 1, 39 do take(V(x0 + (x1 - x0) * i / 40, y0 + (y1 - y0) * j / 40, 0)) end
        end
    end
    return all
end

local function along(deg) return V(math.sin(math.rad(deg)), math.cos(math.rad(deg)), 0) end
spots.along = along
local function way(a, b) return math.deg(math.atan2(b.x - a.x, b.y - a.y)) end
spots.way = way

-- How good a place in the play area is: flown there already, no edge in between, ahead rather than behind, not too
-- near and not too far, and not where the last one was.
local function worth(p, near_m, far_m, last)
    local d = apart(p, drone.pos)
    local off = math.abs((way(drone.pos, p) - drone.course + 180) % 360 - 180)
    return (if flown[cell(p)] then 1 else 0) + (if clear(drone.pos, p) then 1.5 else 0) + rng.unit() - math.rad(off)
        - math.max(0, near_m - d) / 15 - math.max(0, d - far_m) / 30 - (if last and apart(p, last) < 15 then 3 else 0)
end

-- For the tower: 40 to 60 m ahead of the quad. nil: nowhere now. The second: how many places there were to choose from.
function spots.ahead(wide, home_m, last)
    local at, best = nil, -math.huge
    if spots.bounded() then
        local all = in_area(wide + FENCE, home_m)
        for _, p in all do
            local q = worth(p, 40, 60, last)
            if q > best then at, best = p, q end
        end
        return at, #all
    end
    for i = 1, 60 do
        local off = rng.range(-1, 1) * (if i <= 30 then 60 else 180)
        local p = drone.pos + along(drone.course + off) * rng.range(40, 60)
        local out = apart(p, field.home)
        if out <= field.radius - 10 and out >= home_m then
            local q = (if flown[cell(p)] then 3 else 0) - math.rad(math.abs(off)) + rng.unit()
            if q > best then at, best = p, q end
        end
    end
    return at, 0
end

-- The least there may be from something so wide to a station that is up.
local function clearance(wide, apart_m, t) return math.max(apart_m, wide + t.wide + 8) end

-- For the box and the gate: clear of the stations that are up, round the first of them, and near home rather than far out.
function spots.beside(wide, home_m, apart_m, taken)
    local at, best = nil, -math.huge
    local function take(p, q)
        for _, t in taken do if apart(p, t.at) < clearance(wide, apart_m, t) then return end end
        if q > best then at, best = p, q end
    end
    if spots.bounded() then
        for _, p in in_area(wide + FENCE, home_m) do take(p, worth(p, 25, 70, nil)) end
        return at
    end
    local from = if taken[1] then taken[1].at else drone.pos
    for _ = 1, 60 do
        local p = from + along(rng.range(-180, 180)) * rng.range(apart_m + 2, 55)
        local out = apart(p, field.home)
        if out <= field.radius - wide and out >= home_m then
            take(p, (if flown[cell(p)] then 2 else 0) - out / 40 + rng.unit())
        end
    end
    return at
end

-- For a structure: so wide to each side, so far from the take-off, and so much room to every station that is up. As near
-- to where the pilot stands as there is room, but not all on one side.
function spots.site(wide, home_m, apart_m, taken)
    local at, best = nil, -math.huge
    local function take(p, q)
        for _, t in taken do if apart(p, t.at) < wide + t.wide + apart_m then return end end
        if q > best then at, best = p, q end
    end
    if spots.bounded() then
        for _, p in in_area(wide + FENCE, home_m) do take(p, worth(p, 25, 90, nil)) end
        return at
    end
    for _ = 1, 90 do
        local out = rng.range(home_m, math.max(home_m, field.radius - wide))
        local p = field.home + along(rng.range(-180, 180)) * out
        take(p, (if flown[cell(p)] then 0.5 else 0) - out / 40 + rng.unit())
    end
    return at
end

-- How high the ground at p is known to be over the take-off. What stands there is as much higher.
function spots.rise(p) return field.ground(p) or 0 end

-- A height for the middle of something r high to each side, lift higher than h: over the least height and as much
-- higher than that, and under the ceiling.
function spots.height(h, r, rise, lift)
    local low = rise + field.floor + r
    return math.clamp(math.max(h, low) + lift, low, math.max(low, field.top - r))
end

return spots
