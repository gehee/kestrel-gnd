-- The field a world is made in: how far it goes, how high it may be, and how much room there is round a place in it.
-- Axes as in util.luau: x north, y east.
local u = require("util")
local V = vector.create
local sqrt, max, min, huge = math.sqrt, math.max, math.min, math.huge

local ground = {}
local FENCE = 2                                   -- the least between anything put up and an edge, m

-- Metres from a place to the nearest edge of the play area; under 0 outside of it.
local function room_of(c, x, y)
    local near, inside = huge, false
    local a = c[#c]
    for _, b in c do
        local dx, dy, px, py = b.x - a.x, b.y - a.y, x - a.x, y - a.y
        local l = dx * dx + dy * dy
        local f = if l > 0 then min(1, max(0, (px * dx + py * dy) / l)) else 0
        local ex, ey = px - f * dx, py - f * dy
        near = min(near, ex * ex + ey * ey)
        if (b.y > y) ~= (a.y > y) and px < py / dy * dx then inside = not inside end
        a = b
    end
    return if inside then sqrt(near) else -sqrt(near)
end

-- As it is now. off: a world is laid out round the nearest of places so far apart, so that it is the same one at the next
-- flight too, taken off some steps away (in a play area); most: no farther than this from there.
-- stands: the quad is still on the ground, and will be taken off from there.
function ground.now(off, most, stands)
    local from = if stands then drone.pos else field.home
    local home = V(from.y, from.x, 0)
    local g = { home = home, take_off = home, low = field.floor, top = field.top, bounded = field.area ~= nil and not field.indoor }
    if g.bounded then
        local c = {}
        for i, p in field.area do c[i] = V(p.y, p.x, 0) end
        g.x0, g.x1, g.y0, g.y1 = huge, -huge, huge, -huge
        for _, p in c do g.x0, g.x1, g.y0, g.y1 = min(g.x0, p.x), max(g.x1, p.x), min(g.y0, p.y), max(g.y1, p.y) end
        if off then
            local o, by = c[1], off * 1.4         -- (a little less than its root of two)
            g.home = V(o.x + u.round((home.x - o.x) / by) * by, o.y + u.round((home.y - o.y) / by) * by, 0)
        end
        if most then                              -- (a very big one: as much of it as is near)
            local x, y = u.clamp(g.home.x, g.x0, g.x1), u.clamp(g.home.y, g.y0, g.y1)
            g.x0, g.x1, g.y0, g.y1 = max(g.x0, x - most), min(g.x1, x + most), max(g.y0, y - most), min(g.y1, y + most)
        end
        g.edge = function(x, y) return room_of(c, x, y) - FENCE end
    else
        local r = if most then min(field.radius, 120) else field.radius
        g.reach = r
        g.x0, g.x1, g.y0, g.y1 = home.x - r, home.x + r, home.y - r, home.y + r
        g.edge = function(x, y) return r - sqrt((x - home.x) ^ 2 + (y - home.y) ^ 2) end
    end
    -- How much higher than the take-off the ground is there, as far as that is known.
    g.rise = function(x, y) return u.clamp(field.ground(V(y, x, 0)), 0, 20) end
    return g
end

return ground
