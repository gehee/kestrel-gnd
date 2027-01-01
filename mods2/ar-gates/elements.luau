-- What a made course is put together from: a gate, a sweep, a slalom, a loop. Each is a way through the air with the
-- gates on it, worked out once from its own beginning (x to the right, y ahead, z up) and then put where it is wanted.
-- It uses nothing of the goggles.
local V = vector.create
local sin, cos, pi, rad = math.sin, math.cos, math.pi, math.rad

local elements = {}

-- ---- a way, flown step by step: where it is, which way it goes, and which way is up on it

local way = {}
way.__index = way

local function new_way(step)
    return setmetatable({ step = step, at = V(0, 0, 0), on = V(0, 1, 0), up = V(0, 0, 1), side = 1, p = { V(0, 0, 0) }, ups = { V(0, 0, 1) }, gates = {} }, way)
end

local function turned(a, b, k) return a * cos(k) + b * sin(k) end      -- a, turned by k towards b (square to it)

function way:keep()
    table.insert(self.p, self.at)
    table.insert(self.ups, self.up)
end

function way:gate(twin)                                    -- here, across the way; twin: it is that one once more
    table.insert(self.gates, { pos = self.at, on = self.on, i = #self.p, twin = twin })
end

function way:go(long)
    local n = math.max(1, math.ceil(long / self.step))
    local from = self.at
    for k = 1, n do
        self.at = from + self.on * (long * k / n)
        self:keep()
    end
end

-- Along, and meanwhile so far to the side and up, softly: it ends going the way it began.
function way:shift(long, aside, rise)
    local n = math.max(2, math.ceil(long / self.step))
    local from, right = self.at, vector.cross(self.on, V(0, 0, 1)) * self.side
    for k = 1, n do
        local s = (1 - cos(pi * k / n)) / 2
        self.at = from + self.on * (long * k / n) + right * (aside * s) + V(0, 0, rise * s)
        self:keep()
    end
end

-- A level turn to the element's side, climbing meanwhile.
function way:turn(radius, degrees, rise)
    local a = rad(degrees)
    local n = math.max(2, math.ceil(radius * a / self.step))
    local from, on, right = self.at, self.on, vector.cross(self.on, V(0, 0, 1)) * self.side
    local mid = from + right * radius
    for k = 1, n do
        local t = a * k / n
        self.at = mid - turned(right, -on, t) * radius + V(0, 0, (rise or 0) * k / n)
        self.on = turned(on, right, t)
        self:keep()
    end
end

-- The nose pulled up (over 0) or pushed down so many degrees, round a circle.
function way:pull(radius, degrees)
    local s = if degrees > 0 then 1 else -1
    local a = rad(math.abs(degrees))
    local n = math.max(2, math.ceil(radius * a / self.step))
    local on, up = self.on, self.up * s
    local mid = self.at + up * radius
    for k = 1, n do
        local t = a * k / n
        self.at = mid - turned(up, -on, t) * radius
        self.on = turned(on, up, t)
        self.up = turned(up, -on, t) * s
        self:keep()
    end
end

function way:roll() self.up = -self.up end                 -- upside down, or back

-- ---- what there is

-- low: the least the middle of its lowest gate is over the ground. What is flown nose down or upside down has room
-- under it to be finished late. A: the number that may vary (0 to 1).
local KINDS = {
    start = { name = "START", low = 9, fly = function(w) w:go(14) w:gate() w:go(8) end },
    gate = { name = "STRAIGHT", low = 8, fly = function(w) w:go(14) w:gate() w:go(8) end },
    -- EASY
    wide_turn = { name = "WIDE TURN", low = 8, turns = true, fly = function(w, a) w:go(14) w:gate() w:turn(18, 60 + 40 * a) w:gate() w:go(8) end },
    step_up = { name = "STEP UP", low = 8, fly = function(w) w:go(14) w:gate() w:shift(25, 0, 3.5) w:gate() w:go(8) end },
    step_down = { name = "STEP DOWN", low = 8, fly = function(w) w:go(14) w:gate() w:shift(25, 0, -3.5) w:gate() w:go(12) end },
    -- MEDIUM
    turn = { name = "TURN", low = 8, turns = true, fly = function(w, a) w:go(12) w:gate() w:turn(13, 70 + 50 * a) w:gate() w:go(8) end },
    slalom = { name = "SLALOM", low = 8, turns = true, fly = function(w)
        w:go(12)
        w:gate()
        for k = 1, 3 do
            w:shift(19, if k % 2 == 1 then 7 else -7, 0)
            w:gate()
        end
        w:go(8)
    end },
    hairpin = { name = "HAIRPIN", low = 8, turns = true, fly = function(w) w:go(12) w:gate() w:turn(11, 180) w:gate() w:go(8) end },
    climb = { name = "CLIMB", low = 8, fly = function(w) w:go(12) w:gate() w:shift(27, 0, 10) w:gate() w:go(8) end },
    dive = { name = "DIVE", low = 10, fly = function(w) w:go(12) w:gate() w:shift(27, 0, -10) w:gate() w:go(16) end },
    -- HARD
    tight_slalom = { name = "SLALOM", low = 9, turns = true, fly = function(w)
        w:go(12)
        w:gate()
        for k = 1, 3 do
            w:shift(15, if k % 2 == 1 then 6 else -6, 0)
            w:gate()
        end
        w:go(8)
    end },
    tight_hairpin = { name = "HAIRPIN", low = 9, turns = true, fly = function(w) w:go(12) w:gate() w:turn(8, 180) w:gate() w:go(8) end },
    ladder = { name = "LADDER", low = 9, turns = true, fly = function(w)       -- three over each other, round and up
        w:go(12)
        w:gate()
        for _ = 1, 2 do
            w:turn(9, 360, 8.5)
            w:gate()
        end
        w:go(8)
    end },
    power_loop = { name = "POWER LOOP", low = 14, fly = function(w)     -- through, up and back over it, and through again
        w:go(16)
        w:gate()
        w:pull(7.5, 180)
        w:gate()
        w:pull(7.5, 180)
        w:gate(1)
        w:go(14)
    end },
    split_s = { name = "SPLIT-S", low = 14, fly = function(w)           -- through the upper, half a roll, back through the lower
        w:go(16)
        w:gate()
        w:go(8)
        w:roll()
        w:pull(8, 180)
        w:go(8)
        w:gate()
        w:go(14)
    end },
    dive_gate = { name = "DIVE GATE", low = 14, fly = function(w)       -- over it, straight down through it, and out level
        w:go(14)
        w:gate()
        w:go(6)
        w:pull(7, -90)
        w:go(3)
        w:gate()
        w:go(4)
        w:pull(8, 90)
        w:go(5)
        w:gate()
        w:go(16)
    end },
}
elements.KINDS = KINDS

-- One of them as it is by itself, in steps so many metres long: { p, ups, gates, to (its end), turn (how much its
-- way out is turned, radians, clockwise), low, high (of its gates) }. side: 1 to the right, -1 to the left.
function elements.shape(kind, side, a, step)
    local w = new_way(step)
    w.side = if KINDS[kind].turns then side else 1
    KINDS[kind].fly(w, a)
    local low, high = math.huge, -math.huge
    for _, g in w.gates do low, high = math.min(low, g.pos.z), math.max(high, g.pos.z) end
    for _, at in w.p do low, high = math.min(low, at.z), math.max(high, at.z) end
    return { p = w.p, ups = w.ups, gates = w.gates, to = w.at, turn = math.atan2(w.on.x, w.on.y), low = low, high = high }
end

-- ---- from one to the next: a soft curve that leaves the one as it ends and comes to the other as it begins

-- From a, heading h, to b, heading h2 (radians, clockwise from y): how far its two handles reach (as in any drawing
-- program). So long, it is the arc of a circle wherever an arc would do.
function elements.join(a, h, b, h2)
    local dx, dy = b.x - a.x, b.y - a.y
    local far = math.sqrt(dx * dx + dy * dy)
    local go = math.atan2(dx, dy)
    local function off(q) return math.abs((q - go + pi) % (2 * pi) - pi) end
    local turn = math.clamp(off(h) + off(h2), 0.01, 4.4)
    return far * 2 / 3 * math.tan(turn / 4) / sin(turn / 2)
end

-- The place on it, t from 0 to 1.
function elements.along(a, h, b, h2, reach, t)
    local u = 1 - t
    local p = a * (u * u * u + 3 * u * u * t) + b * (t * t * t + 3 * u * t * t)
        + V(sin(h), cos(h), 0) * (3 * u * u * t * reach) - V(sin(h2), cos(h2), 0) * (3 * u * t * t * reach)
    return V(p.x, p.y, a.z + (b.z - a.z) * (1 - cos(pi * t)) / 2)
end

return elements
