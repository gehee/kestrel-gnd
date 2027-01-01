-- Small sums that everything drawn here needs.
local V = vector.create
local look = {}

-- How many pixels a metre is, one metre off: the goggles' lens, 1920 wide.
look.LENS = 866

function look.mix(a, b, k) return a + (b - a) * k end

-- Which way a line from a to b goes: facing and pitch, in degrees.
function look.way(d)
    local flat = math.sqrt(d.x * d.x + d.y * d.y)
    return math.deg(math.atan2(d.x, d.y)), math.deg(math.atan2(d.z, flat))
end

-- How a thing is turned whose front looks along nose and whose upper side along up: facing, pitch, roll.
function look.turned(nose, up)
    local facing, pitch = look.way(nose)
    return facing, pitch, math.deg(math.atan2(-vector.cross(nose, up).z, up.z))
end

-- Through p1 and p2, on its way from p0 to p3 (Catmull-Rom).
function look.curve(p0, p1, p2, p3, t)
    local t2 = t * t
    return (p1 * 2 + (p2 - p0) * t + (p0 * 2 - p1 * 5 + p2 * 4 - p3) * t2 + (p1 * 3 - p0 - p2 * 3 + p3) * (t2 * t)) * 0.5
end

-- The longest side of a model: its size as it is in its file.
function look.side(m) return math.max(m.length, m.width, m.height) end

return look
