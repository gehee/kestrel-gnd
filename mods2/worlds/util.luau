-- Small things the makers of the two worlds share: vectors, flat shapes cut by planes, colours in low-poly light,
-- and numbers by chance that come out the same everywhere.
--
-- Inside the makers x is north, y is east and z is DOWN (over the take-off a height is -z). u.out() turns a
-- place into the goggles' own axes (x east, y north, z up), and u.back() one of theirs into these.
local u = {}
local V = vector.create
local dot, cross, norm = vector.dot, vector.cross, vector.magnitude
local floor, sin, cos, sqrt, max, min, pi = math.floor, math.sin, math.cos, math.sqrt, math.max, math.min, math.pi
local bxor, lshift, rshift = bit32.bxor, bit32.lshift, bit32.rshift

u.UP = V(0, 0, -1)

function u.out(p) return V(p.y, p.x, -p.z) end
u.back = u.out                                 -- (there and back are the same)

function u.unit(a)
    local l = norm(a)
    return if l > 1e-9 then a / l else V(0, 0, 1)
end
local unit = u.unit

function u.along(a) return V(cos(a), sin(a), 0) end
function u.lerp(a, b, k) return a + (b - a) * k end
function u.clamp(x, a, b) return max(a, min(b, x)) end
function u.smooth(x)
    x = max(0, min(1, x))
    return x * x * (3 - 2 * x)
end
function u.hypot(x, y) return sqrt(x * x + y * y) end
function u.round(x) return if x < 0 then -floor(0.5 - x) else floor(x + 0.5) end

-- How far p is from the line between a and b.
function u.near_segment(a, b, p)
    local d = b - a
    local l = dot(d, d)
    if l > 1e-9 then a += d * max(0, min(1, dot(p - a, d) / l)) end
    return norm(a - p)
end

-- What of a flat shape is on the side of a plane its normal points to (keep 1), or on the other (-1).
function u.clip(shape, at, normal, keep)
    local out = {}
    local n = #shape
    if n == 0 then return out end
    normal *= keep
    local a = shape[n]
    local da = dot(a - at, normal)
    local k = 0
    for i = 1, n do
        local b = shape[i]
        local db = dot(b - at, normal)
        if (da >= 0) ~= (db >= 0) then k += 1; out[k] = a + (b - a) * (da / (da - db)) end
        if db >= 0 then k += 1; out[k] = b end
        a, da = b, db
    end
    return if k < 3 then {} else out
end

-- The way flown from a to b goes through a disc: how far along the step, or nil.
function u.through(c, n, r, a, b)
    local da, db = dot(a - c, n), dot(b - c, n)
    if (da < 0) == (db < 0) or da == db then return nil end
    local f = da / (da - db)
    return if norm(a + (b - a) * f - c) <= r then f else nil
end

-- ---- chance

local Dice = {}
Dice.__index = Dice
function Dice:next()
    local s = self.s
    s = bxor(s, lshift(s, 13))
    s = bxor(s, rshift(s, 17))
    s = bxor(s, lshift(s, 5))
    self.s = s
    return s
end
function Dice:seed(v)
    v = v % 4294967296
    self.s = if v == 0 then 1 else v
    for _ = 1, 4 do self:next() end
end
function Dice:unit() return rshift(self:next(), 8) / 16777216 end
function Dice:within(a, b) return a + (b - a) * self:unit() end
function u.dice(v)
    local d = setmetatable({ s = 1 }, Dice)
    d:seed(v)
    return d
end

-- ---- colours

u.GRASS, u.MEADOW = V(0.34, 0.47, 0.26), V(0.53, 0.57, 0.32)
u.EARTH, u.CLAY = V(0.46, 0.31, 0.22), V(0.62, 0.45, 0.32)
u.ROCK, u.DEEP_ROCK = V(0.63, 0.57, 0.55), V(0.36, 0.33, 0.40)
u.CUT = V(0.88, 0.83, 0.74)                    -- dressed stone
u.WATER, u.FOAM = V(0.29, 0.58, 0.77), V(0.86, 0.95, 1.0)
u.HAZE = V(0.62, 0.66, 0.76)
u.WARN = V(1.0, 0.72, 0.15)
-- (the theme's: as it is without another one)
u.NEXT, u.AFTER, u.OTHER, u.DARK = V(0.7, 1.0, 0.0), V(0.0, 0.9, 1.0), V(0.55, 0.62, 0.7), V(0.024, 0.125, 0.2)

local SUN = unit(V(-0.52, 0.60, -0.62))
u.SUN = SUN
local COOL, WARM = V(0.44, 0.47, 0.60), V(1.20, 1.05, 0.84)

-- A colour in the sun, on a face that looks along n: warm in the light, cool in the shade.
function u.shade(c, n)
    local k = max(0, min(1, dot(n, SUN) * 0.78 + 0.24))
    local l = COOL + (WARM - COOL) * k
    local up = max(0, -n.z) * 0.10
    return V(min(1, c.x * (l.x + up)), min(1, c.y * (l.y + up)), min(1, c.z * (l.z + up)))
end
function u.vary(c, dice, by)
    local k, w = 1 + dice:within(-by, by), dice:within(-by, by) * 0.3
    return V(max(0, min(1, c.x * (k + w))), max(0, min(1, c.y * k)), max(0, min(1, c.z * (k - w))))
end
-- How much of the haze is before something so far away.
function u.haze(d) return 0.42 * max(0, min(1, (d - 45) / 230)) end

return u
