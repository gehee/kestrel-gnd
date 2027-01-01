-- The loop gate: a ring flown through, looped over the top of and flown through again, the same way.
local spots = require("spots")
local height = require("height")
local V = vector.create
local gate = {}

local RADIUS, MARGIN = 3, 1.5                  -- of the ring; and past it still counts
local HIGH = 9                                 -- its middle over the take-off, before the lift
local ROOM = 10                                -- over its middle, under the ceiling
local SIDE = 12                                -- over the top no farther to a side than this
local HOME, APART = 30, 28                     -- from the take-off, and from the other stations
local WITHIN = 6                               -- seconds for the loop

-- on: what it tells: loop(seconds, off).
function gate.new(on)
    local g = {
        placed = false, wide = 5, pos = nil, facing = 0, normal = nil, radius = RADIUS,
        looping = false, over = false, since = 0, within = WITHIN,
        dir = 0,                               -- through it this way, the loop not closed yet
        lit_at = -math.huge,                   -- a loop closed, last
    }
    local place_at, begun, off = -math.huge, 0, 0

    local function stand(at)
        local rise = spots.rise(at)
        local high = math.min(spots.height(HIGH, RADIUS, rise, height.lift()), field.top - ROOM)
        return if high < rise + field.floor + RADIUS - 1e-9 then nil else high
    end

    -- Another height was chosen: it stands there now. A loop begun is over.
    function g.raise()
        if not g.placed then return end
        g.pos = V(g.pos.x, g.pos.y, stand(g.pos) or g.pos.z)
        g.dir, g.over, g.looping = 0, false, false
    end

    local function place(taken)
        local at = spots.beside(RADIUS + 2, HOME, APART, taken)
        if not at then return end
        local high = stand(at)
        if not high then return end            -- no room to loop over it under the ceiling
        -- It stands along the line from the take-off: neither way through it is at the pilot.
        g.facing = spots.way(field.home, at) + 90
        g.normal = spots.along(g.facing)
        g.pos = V(at.x, at.y, high)
        g.placed, g.dir = true, 0
    end

    local function cross(a, b, dt)
        local da, db = vector.dot(a - g.pos, g.normal), vector.dot(b - g.pos, g.normal)
        if (da < 0) == (db < 0) or da == db then return end
        local k = da / (da - db)
        local r = a + (b - a) * k - g.pos
        local at = time.now - dt * (1 - k)
        local dir = if db > da then 1 else -1
        local wide, reach = vector.magnitude(r), RADIUS + MARGIN
        if wide <= reach then                  -- through it
            local closed = g.dir == dir and g.over
            local secs, mean = at - begun, (off + wide / reach) / 2
            g.dir, begun, off, g.over = dir, at, wide / reach, false      -- (and from here the next one)
            if closed then
                g.lit_at = at
                on.loop(secs, mean)
            end
        elseif g.dir == -dir and r.z > RADIUS - 0.5 and math.sqrt(r.x ^ 2 + r.y ^ 2) < SIDE then
            g.over = true                      -- back over the top
        end
    end

    -- Each picture: the quad flew from a to b.
    function g.fly(a, b, dt, taken)
        if field.far then return end
        if not g.placed and time.now >= place_at then
            place_at = time.now + 2
            place(taken)
        end
        if not g.placed then return end
        if g.dir ~= 0 and time.now - begun > WITHIN then g.dir = 0 end
        cross(a, b, dt)
        g.looping = g.dir ~= 0
        g.since = if g.looping then time.now - begun else 0
    end

    function g.where() return g.pos end
    return g
end

return gate
