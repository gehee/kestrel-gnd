-- The trick box: a cube in the air that asks for a move and shows it flown. Which tricks were turned is the goggles'
-- to say (mode.trick); the box knows whether the quad was in it.
local spots = require("spots")
local height = require("height")
local moves = require("moves")
local V = vector.create
local box = {}

local SIDE, LEAST = 12, 8                      -- metres; under a low ceiling it is smaller
local HIGH = 16                                -- its middle over the take-off, before the lift
local HOME, APART = 30, 28                     -- from the take-off, and from the other stations
local SLACK = 2                                -- out of it by this much is still in it
local LATE = 1                                 -- seconds: a trick is read a moment after it ends
local DEEP = 8                                 -- moves that end lower are asked for with the box's foot this high

-- Betaflight levels the quad: it does not turn over, so a yaw spin is all there is to ask for.
-- (drone.angle_mode is not there in every version. Without it the box asks for any move.)
local function levelled() return (drone :: any).angle_mode == true end

function box.new()
    local b = {
        placed = false, wide = 8.5, pos = nil, side = SIDE, yaw = 0,
        inside = false, asked = nil, move = nil, level = 0,
        lit_at = -math.huge,                   -- a trick in it, last
    }
    local place_at, in_at = -math.huge, -math.huge
    local foot = 0                             -- how high its lowest side is over the ground
    local level_flight = levelled()

    -- Another move: no harder than its level, never the one before, none that cannot be flown here.
    function b.ask()
        local able, all = {}, {}
        for _, m in moves do
            if (not level_flight or m.kind == "yaw_spin") and not (m.deep and foot < DEEP) then
                table.insert(all, m)
                if m ~= b.move and m.level <= b.level then table.insert(able, m) end
            end
        end
        if #able == 0 then able = all end
        b.move = if #able > 0 then able[rng.int(1, #able)] else nil
        b.asked = if b.move then b.move.name else nil
    end

    local function stand(at, rise)
        local high = spots.height(HIGH, b.side / 2, rise, height.lift())
        b.pos = V(at.x, at.y, high)
        foot = high - b.side / 2 - rise
    end

    -- Another height was chosen: it stands there now, and asks for the same move if that can be flown there.
    function b.raise()
        if not b.placed then return end
        stand(b.pos, spots.rise(b.pos))
        b.inside, in_at = false, -math.huge
        if b.move and b.move.deep and foot < DEEP then b.ask() end
    end

    local function place(taken)
        local at = spots.beside(SIDE * 0.7072, HOME, APART, taken)
        if not at then return end
        local rise = spots.rise(at)
        local room = field.top - rise - field.floor
        if room < LEAST then return end
        b.side = math.min(SIDE, room)
        stand(at, rise)
        -- Seen from the take-off the move shown flies across, not at the pilot.
        b.yaw = spots.way(field.home, at) + 90
        b.placed, b.move = true, nil
        b.ask()
    end

    function b.fly(at, taken)
        if field.far then return end
        if levelled() ~= level_flight then
            level_flight = not level_flight
            if b.placed then b.ask() end
        end
        if not b.placed and time.now >= place_at then
            place_at = time.now + 2
            place(taken)
        end
        if b.placed then
            local d, half = at - b.pos, b.side / 2 + SLACK
            b.inside = math.abs(d.x) <= half and math.abs(d.y) <= half and math.abs(d.z) <= half
            if b.inside then in_at = time.now end
        end
    end

    -- A trick was read. nil: it was not turned in the box. Else whether it is the move asked for.
    function b.trick(t)
        if not b.placed or t.kind == "orbit" then return nil end
        if time.now - in_at > math.max(0, t.secs) + LATE then return nil end
        b.lit_at = time.now
        local m = b.move
        return m ~= nil and m.kind == t.kind and (t.kind ~= "flip" or (t.dir > 0) == (m.dir > 0))
    end

    function b.where() return b.pos end
    return b
end

return box
