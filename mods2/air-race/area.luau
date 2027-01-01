-- Where things may be: how much room there is round a place, in a play area of any shape.
-- Places are vectors as drone.pos is one: x east, y north. The take-off is at field.home.
local V = vector.create
local area = {}
local function from_home(p) return vector.magnitude(V(p.x - field.home.x, p.y - field.home.y, 0)) end

local FENCE = 2                -- the least between anything put up and an edge, m
area.FENCE = FENCE

local floor, sqrt, huge, max, min = math.floor, math.sqrt, math.huge, math.max, math.min

-- A table of how much room there is, a square of n by n cells. x0, y0: its corner. corners: what it was made from.
local map = nil                -- { n, x0, y0, dx, dy, half, room = {}, widest, corners }

local function room_of(c, x, y)       -- metres to the nearest edge; under 0 outside
    local near, inside = huge, false
    local a = c[#c]
    for _, b in c do
        local ax, ay = a.x, a.y
        local dx, dy, px, py = b.x - ax, b.y - ay, x - ax, y - ay
        local l = dx * dx + dy * dy
        local f = if l > 0 then min(1, max(0, (px * dx + py * dy) / l)) else 0
        local ex, ey = px - f * dx, py - f * dy
        near = min(near, ex * ex + ey * ey)
        if (b.y > y) ~= (ay > y) and px < (y - ay) / dy * dx then inside = not inside end
        a = b
    end
    return if inside then sqrt(near) else -sqrt(near)
end

local function from_corners(c)
    local x0, y0, x1, y1 = huge, huge, -huge, -huge
    for _, p in c do x0, y0, x1, y1 = min(x0, p.x), min(y0, p.y), max(x1, p.x), max(y1, p.y) end
    local n = 32
    local dx, dy = max(0.01, (x1 - x0) / n), max(0.01, (y1 - y0) / n)
    local m = { n = n, x0 = x0, y0 = y0, dx = dx, dy = dy, half = sqrt(dx * dx + dy * dy) / 2, room = table.create(n * n, 0), widest = 0, corners = table.clone(c) }
    local bx, by, best = 0, 0, -huge
    for i = 0, n * n - 1 do
        local x, y = x0 + (i % n + 0.5) * dx, y0 + (floor(i / n) + 0.5) * dy
        local r = room_of(c, x, y)
        m.room[i + 1] = r
        if r > best then best, bx, by = r, x, y end
    end
    -- The widest place, from the best cell on.
    local step = m.half
    while step > 0.02 do
        local better = false
        for k = 0, 7 do
            local x, y = bx + math.cos(k * math.pi / 4) * step, by + math.sin(k * math.pi / 4) * step
            local r = room_of(c, x, y)
            if r > best then best, bx, by, better = r, x, y, true end
        end
        if not better then step /= 2 end
    end
    m.widest = best
    return m
end

-- In every picture: the table anew, if the pilot has made another area.
function area.look()
    local c = field.area
    if not c or not field.bounded then map = nil; return end
    local same = map ~= nil and #map.corners == #c
    if same then for i, p in c do same = same and map.corners[i] == p end end
    if not same then map = from_corners(c) end
end

function area.widest() return if map then map.widest else 0 end

-- Whether p has so much room to every edge.
function area.at_least(p, m)
    if not map then return false end
    local n = map.n
    local i, j = floor((p.x - map.x0) / map.dx), floor((p.y - map.y0) / map.dy)
    if i < 0 or j < 0 or i >= n or j >= n then return false end
    local x, y = p.x - map.x0 - (i + 0.5) * map.dx, p.y - map.y0 - (j + 0.5) * map.dy
    local off, r = sqrt(x * x + y * y) + 1e-3, map.room[j * n + i + 1]      -- (the room changes no faster than this)
    if r - off >= m then return true end
    if r + off < m then return false end
    return room_of(map.corners, p.x, p.y) >= m
end

-- Up to want places anywhere in it alike, each with that much room and clear m from the take-off.
function area.spots(room, clear, want)
    local out, cells = {}, {}
    if not map or room > map.widest + 0.1 then return out end
    for at, r in map.room do if r + map.half >= room then table.insert(cells, at - 1) end end
    if #cells == 0 then return out end
    for _ = 1, want * 6 do
        local c = cells[rng.int(1, #cells)]
        local p = V(map.x0 + (c % map.n + rng.unit()) * map.dx, map.y0 + (floor(c / map.n) + rng.unit()) * map.dy, 0)
        if from_home(p) >= clear and area.at_least(p, room) then
            table.insert(out, p)
            if #out == want then break end
        end
    end
    if #out > 0 then return out end
    -- None by luck: looked for all over it, before there is said to be none.
    for _, c in cells do
        for k = 0, 24 do
            local p = V(map.x0 + (c % map.n + 0.1 + 0.2 * (k % 5)) * map.dx, map.y0 + (floor(c / map.n) + 0.1 + 0.2 * floor(k / 5)) * map.dy, 0)
            if from_home(p) >= clear and area.at_least(p, room) then
                table.insert(out, p)
                if #out == want then return out end
            end
        end
    end
    return out
end

-- Whether the way from a to b along the ground stays inside.
function area.clear(a, b)
    local way = V(b.x - a.x, b.y - a.y, 0)
    local steps = math.ceil(vector.magnitude(way) / 4)
    for k = 1, steps do if not area.at_least(a + way * (k / steps), 0) then return false end end
    return true
end

return area
