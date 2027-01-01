-- The racing line: from the quad to the next gate and on through the two after it, a little under their middles,
-- in dashes that run ahead.
local look = require("look")
local V = vector.create

local dash = assets.model("assets/dash.glb")
local PIECE = 2.4                                          -- metres: a dash and the gap before it
local MOST = 240                                           -- metres of line, and no more
local CROWD = MOST // PIECE + 2
local STEP = 1.2                                           -- metres from one place worked out to the next
local BELOW = V(0, 0, -1.25)

local line = {}
local crowd
local shown = 0
local pts, along = {}, {}

function line.lost() crowd, shown = nil, 0 end

local function hide(from)
    for i = from, shown do crowd:hide(i) end
    shown = math.min(shown, from - 1)
end

function line.none() if crowd then hide(1) end end

local dashes

function line.update(places, nextOne, colours, eye)
    local n = #places
    if n == 0 then line.none() return end
    local function gate(k) return places[(nextOne - 1 + k) % n + 1].pos + BELOW end

    local count, s = 0, 0
    local function curve(p0, p1, p2, p3)
        local steps = math.max(2, vector.magnitude(p2 - p1) // STEP)
        for k = 0, steps - 1 do
            if s >= MOST then return end
            local q = look.curve(p0, p1, p2, p3, k / steps)
            if count > 0 then s += vector.magnitude(q - pts[count]) end
            count += 1
            pts[count], along[count] = q, s
        end
    end
    local me = eye + BELOW
    curve(me, me, gate(0), if n > 1 then gate(1) else gate(0))
    for k = 1, math.min(n - 1, 2) do curve(gate(k - 2), gate(k - 1), gate(k), gate(k + 1)) end

    dashes(count, s, colours)
end

-- The line of a made course: the way its gates are meant to be flown, loops and all. track: levels.luau's; from: how
-- far along it the quad is; back: the quad has to come round to before the gate again, there first.
local AHEAD = 95                                           -- metres of it
function line.follow(track, from, back, colours, eye)
    local count, s = 0, 0
    local function add(q)
        if count > 0 then s += vector.magnitude(q - pts[count]) end
        count += 1
        pts[count], along[count] = q, s
    end
    local off = V(0, 0, 0)
    if back then
        local a, b = track.at(back), track.at(back + 6)
        local me = eye + BELOW
        a, b = a + BELOW, b + BELOW
        local steps = math.clamp(vector.magnitude(a - me) // STEP, 4, 90)
        for k = 0, steps - 1 do add(look.curve(me, me, a, b, k / steps)) end
        from = back
    else off = eye - track.at(from) end
    for d = 0, AHEAD, STEP do
        local p, up = track.at(from + d)
        -- (from the quad, wherever it is, softly onto the way)
        local k = math.max(0, 1 - d / 14)
        add(p + off * (k * k) - up * 1.25)
    end
    dashes(count, s, colours, eye)
end

-- Pieces of it, each from one place on it to the next.
function dashes(count, s, colours, eye)
    crowd = crowd or scene.many(dash, CROWD)
    crowd.tint = colours.after
    local at, used = 2, 0
    local function place(d)
        while at < count and along[at] < d do at += 1 end
        local a, b = along[at - 1], along[at]
        return look.mix(pts[at - 1], pts[at], if b > a then math.clamp((d - a) / (b - a), 0, 1) else 0)
    end
    local d = PIECE * (time.now * 1.6 % 1)
    while d + PIECE / 2 < 6 do d += PIECE end
    if count >= 2 then
        local from = place(d)
        while d + PIECE <= s and used < CROWD do
            local to, mid = place(d + PIECE), d + PIECE / 2
            local facing, pitch = look.way(to - from)
            used += 1
            local at_mid = (from + to) * 0.5
            local bright = math.min(1, (mid - 6) / 4) * math.min(1, (s - mid) / (0.3 * s))
            if eye then bright *= math.clamp((vector.magnitude(at_mid - eye) - 5) / 4, 0, 1) end   -- (a loop comes back by the lens)
            crowd:put(used, at_mid, facing, nil, pitch)
            crowd:paint(used, nil, bright)
            d += PIECE
            from = to
        end
    end
    if used < shown then hide(used + 1) else shown = used end
end

return line
