-- The ghost lines: the ways the last flights went, as faint lines of light where they were flown, brighter spots
-- running along them the way the quad went. Kept until another game is chosen or the goggles are turned off.
local look = require("look")
local V = vector.create

local KEEP = 3                                             -- flights, besides the one in the air
local POINTS = 4096                                        -- of one flight; full, every second one goes
local GAP = 2                                              -- metres from one to the next, at first
local JUMP = 15                                            -- farther than this between two pictures: not flown
local LEAST = 30                                           -- a flight shorter than this is not kept
local BLOCK = 32                                           -- points looked at together
local REACH, REACH_LEAST = 80, 40                          -- how far off they are drawn
local MANY, MOST = 400, 600                                -- pieces in a picture: over the first, less far; never over the second
local FINE = 18                                            -- metres: up to here a curve through every point
local GONE, FULL = 1.5, 5                                  -- metres: nearer than the first nothing, whole from the second
local BELOW = V(0, 0, -0.6)                                -- under where the camera was
local PULSE, PULSE_SPEED = 30, 12                          -- the bright spots: so far apart, so fast
local STRENGTH = { 0.95, 0.6, 0.4 }                        -- the last flight, the one before it, ...

-- Pieces of a line: short ones near, long and wide ones far off.
local KINDS = {
    { model = assets.model("assets/trace_near.glb"), long = 2 / 3 },
    { model = assets.model("assets/trace_mid.glb"), long = 2 },
    { model = assets.model("assets/trace_far.glb"), long = 4 },
}

local lines = {}
local flights = {}                                         -- the last one first: { p = {}, first = {}, mid = {}, wide = {}, gap }
local now                                                  -- the one in the air
local last, broken = nil, true
local reach = REACH

local function flight() return { p = {}, first = {}, mid = {}, wide = {}, gap = GAP, length = 0 } end

function lines.lost()
    for _, k in KINDS do k.crowd, k.shown = nil, 0 end
end
lines.lost()

function lines.begin() now, last, broken = flight(), nil, true end

function lines.fly()
    if not now then return end
    local here = drone.pos
    if last and vector.magnitude(here - last) > JUMP then broken = true end
    last = here
    local n = #now.p
    local first = broken or n == 0
    if not first then
        local d = vector.magnitude(here - now.p[n])
        if d < now.gap then return end
        now.length += d
    end
    broken = false
    if n == POINTS then
        local p, f, gap = {}, {}, false
        for i = 1, n do
            gap = gap or now.first[i]                      -- (a break is not lost with the point that had it)
            if i % 2 == 1 then
                table.insert(p, now.p[i])
                table.insert(f, gap)
                gap = false
            end
        end
        now.p, now.first, now.gap = p, f, now.gap * 2
    end
    table.insert(now.p, here)
    table.insert(now.first, first)
end

-- Landed: smoothed over its neighbours (the GPS's small steps, not the turns), and in blocks to find what is near.
function lines.finish()
    local f = now
    now = nil
    if not f or f.length < LEAST then return end
    for _ = 1, 2 do
        local was = table.clone(f.p)
        for i = 2, #was - 1 do
            if not f.first[i] and not f.first[i + 1] then f.p[i] = (was[i - 1] + was[i] * 2 + was[i + 1]) * 0.25 end
        end
    end
    for b = 1, #f.p, BLOCK do
        local lo, hi = f.p[b], f.p[b]
        for i = b, math.min(#f.p, b + BLOCK - 1) do
            lo = vector.min(lo, f.p[i])
            hi = vector.max(hi, f.p[i])
        end
        table.insert(f.mid, (lo + hi) * 0.5)
        table.insert(f.wide, 0.5 * vector.magnitude(hi - lo))
    end
    table.insert(flights, 1, f)
    flights[KEEP + 1] = nil
end

function lines.show(count, colours, eye)
    local wanted, drawn = 0, 0
    local used = { 0, 0, 0 }
    local from = eye - BELOW                               -- (to them as they are kept)
    local run = time.now * PULSE_SPEED

    local function piece(kind, a, b, along, strength)
        wanted += 1
        if drawn >= MOST then return end
        local mid = (a + b) * 0.5
        local d = vector.magnitude(mid - from)
        local s = ((along - run) / PULSE) % 1
        local spot = math.min(1, math.exp(-6 * (1 - s)) + math.max(0, 1 - 8 * s))   -- (it comes on slowly behind, goes at once ahead)
        local alpha = strength * math.clamp((d - GONE) / (FULL - GONE), 0, 1) * math.min(1, (reach - d) / (0.4 * reach)) * (0.5 + 0.5 * spot)
        if alpha < 0.01 then return end
        drawn += 1
        used[kind] += 1
        local k = KINDS[kind]
        k.crowd = k.crowd or scene.many(k.model, MOST)
        local facing, pitch = look.way(b - a)
        k.crowd:put(used[kind], mid + BELOW, facing, look.side(k.model) * math.clamp(vector.magnitude(b - a) / k.long, 0.1, 3), pitch)
        k.crowd:paint(used[kind], nil, alpha)
    end

    for back = 1, math.min(count, #flights) do             -- (the last flight first: it is the one not to be cut short)
        local f, strength = flights[back], STRENGTH[back]
        local p, first, n = f.p, f.first, #f.p
        for b, mid in f.mid do
            if vector.magnitude(mid - from) - f.wide[b] <= reach then
                local i = (b - 1) * BLOCK + 1
                local to = math.min(n, b * BLOCK)
                while i <= to do
                    local d = vector.magnitude(p[i] - from)
                    if i > 1 and not first[i] and d < reach then
                        if d < FINE and f.gap <= GAP then  -- near, a curve through them
                            local p1, p2 = p[i - 1], p[i]
                            local p0 = if first[i - 1] then p1 else p[i - 2]
                            local p3 = if i < n and not first[i + 1] then p[i + 1] else p2
                            local a = p1
                            for j = 1, 3 do
                                local c = if j < 3 then look.curve(p0, p1, p2, p3, j / 3) else p2
                                piece(1, a, c, (i - 2 + j / 3) * f.gap, strength)
                                a = c
                            end
                        elseif d >= 2 * FINE and i < to and not first[i + 1] then
                            piece(3, p[i - 1], p[i + 1], i * f.gap, strength)
                            i += 1
                        else
                            piece(2, p[i - 1], p[i], (i - 1) * f.gap, strength)
                        end
                    end
                    i += 1
                end
            end
        end
    end
    local tint = look.mix(colours.text, colours.after, 0.15)
    for kind, k in KINDS do
        if k.crowd then
            k.crowd.tint = tint
            for i = used[kind] + 1, k.shown do k.crowd:hide(i) end
            k.shown = used[kind]
        end
    end
    reach = math.clamp(reach * (if wanted > MANY then 0.97 elseif wanted < 0.8 * MANY then 1.01 else 1), REACH_LEAST, REACH)
end

return lines
