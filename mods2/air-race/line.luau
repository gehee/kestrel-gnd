-- The racing line: from the quad to the next gate and on through those after it, a little under their middles, its
-- light running on to them.
local look = require("look")
local V = vector.create

local beam = assets.model("assets/beam.glb")               -- 0.28 m to each side, 2.8 m of it
local LONG, HALF, MOST = 2.8, 0.28, 260
local STEPS = 24                                           -- places worked out from one gate to the next
local BELOW = V(0, 0, -1.25)

local line = {}
local crowd, shown = nil, 0
local pts, along = {}, {}

function line.lost() crowd, shown = nil, 0 end

-- From a to b, along ta there and tb here (Hermite), f of the way.
local function bend(a, ta, b, tb, f)
    local l, f2 = vector.magnitude(b - a), f * f
    local f3 = f2 * f
    return a * (2 * f3 - 3 * f2 + 1) + ta * (l * (f3 - 2 * f2 + f)) + b * (3 * f2 - 2 * f3) + tb * (l * (f3 - f2))
end

function line.show(all, colours)
    local used = 0
    if #all > 0 then
        crowd = crowd or scene.many(beam, MOST, { size = look.side(beam) })
        crowd.tint = colours.after
        local eye = drone.pos
        local from, on = eye + BELOW, (all[1].pos - eye) / math.max(1, vector.magnitude(all[1].pos - eye))
        local n, s = 0, 0
        for i, g in all do
            local to = g.pos + BELOW
            for j = if i == 1 then 0 else 1, STEPS do
                local q = bend(from, on, to, g.normal, j / STEPS)
                if n > 0 then s += vector.magnitude(q - pts[n]) end
                n += 1
                pts[n], along[n] = q, s
            end
            from, on = to, g.normal
        end
        -- Pieces of it, each from one place on it to the next: the farther off, the longer and wider.
        local at = 2
        local function place(d)
            while at < n and along[at] < d do at += 1 end
            local a, b = along[at - 1], along[at]
            return look.mix(pts[at - 1], pts[at], if b > a then math.clamp((d - a) / (b - a), 0, 1) else 0)
        end
        local d = 6
        local last = place(d)
        while d < s - 0.01 and used < MOST do
            local px = vector.magnitude(last - eye) / look.LENS    -- how large a pixel is there
            local size = math.max(0.12, math.max(1.5 * px, math.min(12 * px, HALF)) / HALF)
            local long = math.min(LONG * size, s - d)
            local mid = d + long / 2
            local to = place(d + long)
            local way = (at - 1 - 0.5) / STEPS                     -- gates along it
            local dash = (mid / 7 - time.now * 0.6) % 1
            local bright = math.min(1, (mid - 6) / 4) * math.min(1, 2 * (1 - way / #all)) * (0.45 + 0.55 * dash)
            local facing, pitch = look.way(to - last)
            used += 1
            crowd:put(used, (last + to) * 0.5, facing, look.side(beam) * size, pitch)
            crowd:paint(used, nil, 0.7 * math.clamp(bright, 0, 1))
            d += long
            last = to
        end
    end
    if crowd then for k = used + 1, shown do crowd:hide(k) end end
    shown = used
end

return line
