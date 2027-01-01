-- The dive tower: four rings lying flat, one over the other, dived through from the top, and a floor to level out
-- above. It counts as a dive once the quad is level again above the floor.
local spots = require("spots")
local height = require("height")
local V = vector.create
local tower = {}

local RADIUS, MARGIN = 3, 1.5                  -- of a ring; and past it still counts
local HIGH = { 26, 20, 14, 8 }                 -- metres over the ground, before the lift; under a low ceiling the first is left out
local FLOOR = 3                                -- (a higher one lifts the rings and the floor by as much: height.lift)
local FOOT = 6                                 -- the floor's widest ring
local HOME = 30                                -- from the take-off, where the pilot stands
local WITHIN = 12                              -- seconds for all of it

local last = nil                               -- where it stood last: not there again, in a play area

-- on: what it tells: ring(), dive(speed, off), low() and missed().
function tower.new(on)
    local t = {
        placed = false, wide = FOOT, ring = {}, foot = nil, raised = false,   -- raised: higher than at the lowest HEIGHT
        through = 0, pulling = false, pull_out = false,
        rings = #HIGH, floor = FLOOR, top = 0,
        no_room = false, narrow = false, low_ceiling = false, width = 2 * (FOOT + 2), clear_of_home = HOME,
    }
    local look_at = -math.huge                 -- no room: looked for again after so long
    local begun, off, speed = 0, 0, 0
    local base = 0                             -- what its heights are counted from: the ground there, and the lift
    local pull_at = -math.huge

    local function stand(at)
        local skip = if height.tall() then 0 else 1
        local k, lift = math.min(1, field.top / HIGH[1 + skip]), height.lift()
        base = lift + math.max(0, math.min(spots.rise(at), field.top - HIGH[1 + skip] * k - lift))
        t.rings = #HIGH - skip
        for i = 1, t.rings do t.ring[i] = V(at.x, at.y, HIGH[i + skip] * k + base) end
        t.foot = V(at.x, at.y, FLOOR + base)
        t.floor, t.raised = FLOOR + lift, lift > 5
        t.top = t.ring[1].z
        t.through, t.pulling = 0, false
        pull_at = -math.huge
    end

    local function place()
        t.low_ceiling = HIGH[#HIGH] * math.min(1, field.top / HIGH[2]) < FLOOR + 3
        if t.low_ceiling then return false end
        local at, count = spots.ahead(FOOT, HOME, last)
        if spots.bounded() then
            t.no_room = count == 0
            t.narrow = spots.widest() < FOOT + 2
        end
        if not at then return false end
        stand(at)
        t.placed = true
        last = at
        return true
    end

    -- Another height was chosen: it stands there now. A dive begun is over.
    function t.raise() if t.placed then stand(t.foot) end end

    -- Was the quad's way from a to b down past the next ring, and through it?
    local function past(a, b, dt)
        local c = t.ring[t.through + 1]
        if not (a.z > c.z and b.z <= c.z) then return end
        local k = (a.z - c.z) / (a.z - b.z)
        local wide = spots.apart(a + (b - a) * k, c)
        local at = time.now - dt * (1 - k)
        if wide > RADIUS + MARGIN then         -- by its side: from the top again
            local was = t.through
            t.through = 0
            if was > 0 then on.missed() end
            return
        end
        if t.through == 0 then begun, off = at, 0 end
        off += wide / (RADIUS + MARGIN) / t.rings
        t.through += 1
        if t.through == t.rings then
            speed = (t.ring[1].z - t.ring[t.rings].z) / math.max(0.1, at - begun)
            t.through, t.pulling = 0, true
        end
        on.ring()
    end

    -- Each picture: the quad flew from a to b.
    function t.fly(a, b, dt)
        if not t.placed then
            if not field.far and time.now >= look_at and not place() and spots.bounded() then look_at = time.now + 2 end
            return
        end
        local sink, least = -drone.climb, FLOOR + base
        if t.pulling then
            if drone.height < least then
                t.pulling = false
                on.low()
            elseif sink < 1 then
                t.pulling = false
                on.dive(speed, off)
            end
        else
            if t.through > 0 and time.now - begun > WITHIN then t.through = 0 end
            past(a, b, dt)
        end
        -- Falling so fast that levelling out (half a second to start, then 1.5 g) ends under the floor.
        if (t.through > 0 or t.pulling) and sink > 4 and drone.height - sink * 0.5 - sink * sink / (2 * 1.5 * 9.81) < least then pull_at = time.now end
        t.pull_out = time.now - pull_at < 0.5
    end

    function t.where() return if t.placed then t.ring[1] else nil end
    return t
end

return tower
