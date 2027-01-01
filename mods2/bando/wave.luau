-- How the building comes up: as one soft front that goes slowly over it. Ahead of it there is nothing; at it the
-- edges light up and the walls rise and fill in; behind it the building stands as it is. It goes from the left of
-- the picture to the right, away from the pilot and up, and is fixed to the world once it has started.
--
-- It waits for the building to be mostly in the picture and near enough. One the pilot is in, or right by, or never
-- turns to, comes up all the same after a time, and what is near the quad fills in slowly: nothing is there all at
-- once in front of it. What is not all there is not hit, passed or counted (there).
local V = vector.create
local dot, norm = vector.dot, vector.magnitude
local clamp, max, min = math.clamp, math.max, math.min

local wave = {}

local NEAR_LEAST, NEAR_MOST, AWAY = 30, 60, 1.3    -- its nearest side: so near it may start; and farther than AWAY times that it waits anew
local IN_VIEW, OUT_OF_VIEW, HOLD = 0.6, 0.45, 0.4  -- so much of it in the picture for so long
local CLOSE, CLOSE_HOLD = 6, 1.0                   -- in it, or this near: it starts after this
local MOST_WAIT = 20                               -- never turned to: it starts by itself
local LASTS, FILL = 7.0, 2.5                       -- from its first edge to its last; and what is by the quad takes this long to fill in,
local BY, FREE = 8, 25                             -- nearer than the first; farther than the second a moment

local state = "none"                               -- "waiting", "running", "done"
local c, n, r, low, high = V(0, 0, 0), V(0, 1, 0), 1, 0, 0
local put_at, began, since, close_since, near = 0, 0, nil, nil, false
local speed, soft = 20, 8
local eye = V(0, 0, 0)

local function flat(v) return V(v.x, v.y, 0) end
local function ease(x)
    x = clamp(x, 0, 1)
    return x * x * (3 - 2 * x)
end

function wave.none() state = "none" end
function wave.put(middle, radius, low_z, high_z)
    c, r, low, high = V(middle.x, middle.y, (low_z + high_z) / 2), max(radius, 1), low_z, high_z
    put_at, since, close_since, near = time.now, nil, nil, false
    state = "waiting"
end
function wave.state() return state end
function wave.near() return near end
function wave.middle() return c end

-- Its middle, and eight places near its rim, high and low.
local function in_view()
    local all, seen = 20, if view.sees(c) then 4 else 0
    for i = 0, 15 do
        local a = math.floor(i / 2) * math.pi / 4
        local z = if i % 2 == 1 then low else low + (high - low) * 0.6
        if view.sees(V(c.x + math.sin(a) * 0.8 * r, c.y + math.cos(a) * 0.8 * r, z)) then seen += 1 end
    end
    return seen / all
end

local function start(inside)
    local on = flat(if inside then drone.forward else c - drone.pos)
    if norm(on) < 0.2 then
        on = flat(drone.vel)
        if norm(on) < 1 then on = V(0, 1, 0) end
    end
    on = vector.normalize(on)
    n = vector.normalize(V(on.y, -on.x, 0) * 0.8 + on * 0.6)
    soft = clamp(r * 0.22, 4, 13)
    speed = (2 * r + (high - low) + soft) / LASTS
    began = time.now
    state = "running"
end

function wave.step(ready)
    eye = drone.pos
    local t = time.now
    if state == "running" and t - began > LASTS + FILL + soft / speed then state = "done" end
    if state ~= "waiting" or not ready then return end
    local off = norm(flat(eye - c)) - r
    local close = off < CLOSE
    close_since = if close then close_since or t else nil
    near = off < clamp(0.9 * r, NEAR_LEAST, NEAR_MOST) * (if near then AWAY else 1)
    local seen = if near then in_view() else 0
    if seen < OUT_OF_VIEW then since = nil
    elseif seen >= IN_VIEW and not since then since = t end
    if (since and t - since >= HOLD) or (close_since and t - close_since >= CLOSE_HOLD) or t - put_at >= MOST_WAIT then start(close) end
end

-- How far behind the front a place is: the front's own way so far, less this, which stays the same for a place.
function wave.way() return (time.now - began) * speed end
function wave.along(p) return dot(p - c, n) + r + p.z - low end
function wave.soft() return soft end
-- Behind the front by this, all stands as it is, wherever the quad is.
function wave.whole() return max(1.6 * soft, soft + FILL * speed) end

-- passed metres behind the front, off metres from the quad: how much of it is there, how bright the front is on it, and how far it still
-- has to come up.
function wave.look(passed, off)
    if passed <= 0 then return 0, 0, 0 end
    local x = passed / soft
    local seen = ease(passed / (soft + FILL * speed * clamp((FREE - off) / (FREE - BY), 0, 1)))
    local glow = if x >= 1.6 then 0 elseif x < 0.3 then ease(x / 0.3) else 1 - ease((x - 0.3) / 1.3)
    return seen, glow, min(soft * 0.35, 3.5) * (1 - ease(x))
end

-- How much of it is there at a place, 0 to 1.
function wave.seen(p)
    if state == "done" then return 1 elseif state ~= "running" then return 0 end
    return (wave.look(wave.way() - wave.along(p), norm(p - eye)))
end

return wave
