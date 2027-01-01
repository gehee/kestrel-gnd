-- The tail: the way flown, kept behind the quad as a body so long, that can be flown into.
--
-- What counts is a line of points, one every 2 m. What is seen is a tube of six flat sides round it, in PIECES of
-- 16 m that stay where they are. Only what has to be new is sent to the goggles: the steps nearest to the quad and
-- the end, as the tail moves on, and the light that runs along it, a few pieces in each picture. So a tail of 600 m
-- takes no more of a picture than one of 100 m.
local V = vector.create
local magnitude, normalize, dot, cross = vector.magnitude, vector.normalize, vector.dot, vector.cross
local min, max, floor, exp, sqrt = math.min, math.max, math.floor, math.exp, math.sqrt

-- The rules
local MOST = 600         -- never longer, metres
local HIT = 2            -- nearer to its middle than this is a hit, from any side
local SAFE = 20          -- this much of it, behind the quad, cannot be hit
local STEP = 2           -- from one point kept to the next
local JUMP = 15          -- farther than this in one picture: not flown, and no tail across it
local LOOK = 1.5         -- the way on for so many seconds,
local WARN = 5           -- and tail this near to it: amber

-- The look
local HALF = 1           -- its body: so far out from the way flown
local SHOWN = 6          -- nothing nearer to the quad along it than this, whole from SAFE
local TIP = 12           -- its end: narrowing to a point over this
local PULSE, RUN = 28, 16   -- brighter stretches run along it to the head: so far apart, so fast
local FADE = 1.2         -- hit, it is gone in this time
local REACH = 150        -- how far off it is seen
local SOLID = 0.86       -- it hides this much of what is behind it
local THIN = 6.8         -- nearer to the eye than this it hides less: flown by, it does not hide the way on
local PANEL = 0.55       -- how light skin.png is between its edges (tools/mods2/make_snake.py)

-- How it is cut up
local SIDES = 6
local PIECE = 8          -- steps in a piece
local PIECES = 40        -- that many hold MOST and more
local KEPT = PIECE * PIECES   -- points
local SINGLES = 20       -- shapes of one step each, for what is seen through: behind the quad, and near the eye
local FRESH = 7          -- pieces that get new light in one picture

local TINT = V(1, 1, 1) / PANEL
local LIGHT = normalize(V(0.22, 0.30, 0.93))   -- where its light comes from: above, a little from one side
local COS, SIN = {}, {}
for s = 1, SIDES do
    local a = (s - 0.5) * 2 * math.pi / SIDES      -- (a flat side on top: the light falls on it)
    COS[s], SIN[s] = math.cos(a), math.sin(a)
end

-- ---- shapes

-- A tube of so many rings: at each ring the two corners of every side, so that a side has a colour of its own.
-- Ring r (from 0), side s (from 1): corners 12 r + 2 s - 1 and 12 r + 2 s.
local function tube(rings)
    local corners, colours, uv, faces = {}, {}, {}, {}
    for r = 0, rings - 1 do
        for s = 1, SIDES do
            local q = s % SIDES + 1
            table.insert(corners, V(COS[s], 2 * r, SIN[s]))
            table.insert(corners, V(COS[q], 2 * r, SIN[q]))
            for u = 0, 1 do
                table.insert(uv, V(u, r / 2, 0))
                table.insert(colours, V(0, 0, 0))
            end
            if r > 0 then
                local b, a = 12 * r + 2 * s - 1, 12 * r + 2 * s - 13   -- this ring's corner, and the one's before
                for _, k in { a, b, a + 1, b, b + 1, a + 1 } do table.insert(faces, k) end
            end
        end
    end
    local shape = assets.mesh(corners, faces, { colors = colours, uv = uv, image = "assets/skin.png", unlit = true, one_side = true, smooth = true })
    return { shape = shape, corners = corners, colours = { colors = colours } }
end

local piece, single = {}, {}
for i = 1, PIECES + 1 do piece[i] = tube(PIECE + 1) end
for i = 1, SINGLES do single[i] = tube(2) end

-- ---- the line of points: number n is at n % KEPT + 1

local at, own, flown = {}, {}, {}      -- where; how far from the one before it; metres flown up to it
local up, ring, lit = {}, {}, {}       -- across it; its six corners, 1 m out; how light each of its sides is
for i = 1, KEPT do ring[i], lit[i] = {}, {} end
local newest, oldest = -1, 0           -- their numbers; newest < oldest: there is none
local stored, length, first_length = 0, 30, 30
local live, over_at, ahead = true, 0, 1e9
local head, way = V(0, 0, 0), V(0, 0, 0)   -- the quad, and where it is in LOOK seconds
local last                             -- where it was in the picture before

local function idx(n) return n % KEPT + 1 end

-- How far p is from the step a to b, at its nearest.
local function off_step(a, b, p)
    local d = b - a
    local l = dot(d, d)
    return magnitude(a + d * (if l > 1e-9 then math.clamp(dot(p - a, d) / l, 0, 1) else 0) - p)
end

-- How near the stretches a0 to a1 and b0 to b1 come to each other.
local function apart(a0, a1, b0, b1)
    local u, v, r = a1 - a0, b1 - b0, a0 - b0
    local a, e, f = dot(u, u), dot(v, v), dot(v, r)
    if e <= 1e-9 then return off_step(a0, a1, b0) end
    if a <= 1e-9 then return off_step(b0, b1, a0) end
    local c, b = dot(u, r), dot(u, v)
    local den = a * e - b * b
    local s = if den > 1e-9 then math.clamp((b * f - c * e) / den, 0, 1) else 0
    local t = (b * s + f) / e
    if t < 0 then t, s = 0, math.clamp(-c / a, 0, 1)
    elseif t > 1 then t, s = 1, math.clamp((b - c) / a, 0, 1) end
    return magnitude(r + u * s - v * t)
end

-- Which way it runs at point n is known once there is one on both sides of it. Then how it stands never changes.
local function stand(n)
    local i, a, b = idx(n), idx(max(n - 1, oldest)), idx(min(n + 1, newest))
    local d = at[b] - at[a]
    local run = if magnitude(d) > 1e-6 then normalize(d) else V(0, 1, 0)
    local u = V(0, 0, 1) - run * run.z
    if magnitude(u) < 0.35 and n > oldest and up[a] then u = up[a] - run * dot(up[a], run) end   -- (straight up or down: as before)
    u = if magnitude(u) > 1e-6 then normalize(u) else V(0, 1, 0)
    local out = cross(u, run)
    up[i] = u
    local ways, light = ring[i], lit[i]
    for s = 1, SIDES do
        ways[s] = u * COS[s] + out * SIN[s]
        local a2 = s * 2 * math.pi / SIDES
        local h = 0.5 + 0.5 * dot(u * math.cos(a2) + out * math.sin(a2), LIGHT)
        light[s] = 0.30 + 0.70 * h * h
    end
end

-- ---- what is there of the pieces

local function number_of(n) return (n - 1) // PIECE end       -- the piece that step n (from point n - 1 to n) is in
local function slot_of(c) return c % (PIECES + 1) + 1 end

local function forget()
    newest, oldest, stored = -1, 0, 0
    for _, p in piece do
        p.number = nil
        p.thing.alpha = 0
    end
    for _, q in single do
        q.step = nil
        q.thing.alpha = 0
    end
end

-- Point n is there: piece c has it, and has to be made again.
local function touch(n)
    for c = number_of(max(n, 1)), n // PIECE do
        local p = piece[slot_of(c)]
        if p.number ~= c then
            p.number, p.every, p.mask, p.seen = c, 1, "", -1e9
            p.lo, p.hi = at[idx(n)], at[idx(n)]
        end
        p.moved = true
        p.lo, p.hi = vector.min(p.lo, at[idx(n)]), vector.max(p.hi, at[idx(n)])
        p.middle = (p.lo + p.hi) * 0.5
        p.radius = magnitude(p.hi - p.lo) * 0.5
    end
end

-- No longer than it may be: the oldest points go while what is left is still that long.
local function trim()
    local was = oldest
    while newest - oldest > 1 and stored - own[idx(oldest + 1)] >= length do
        stored -= own[idx(oldest + 1)]
        oldest += 1
    end
    if oldest == was then return end
    for c = max(0, was // PIECE - 1), (oldest + TIP // STEP) // PIECE do   -- (its end is there now)
        local p = piece[slot_of(c)]
        if p.number == c then
            p.moved = true
            if (c + 1) * PIECE <= oldest then p.number, p.thing.alpha = nil, 0 end
        end
    end
end

local function add(p)
    local d = 0
    if newest >= oldest then
        d = magnitude(p - at[idx(newest)])
        if d < STEP then return end
    end
    if newest - oldest + 1 == KEPT then
        stored -= own[idx(oldest + 1)]
        oldest += 1
    end
    local before = if newest >= oldest then flown[idx(newest)] else 0
    newest += 1
    local i = idx(newest)
    at[i], own[i], flown[i] = p, d, before + d
    stored += d
    if newest > oldest then stand(newest - 1) end
    stand(newest)
    touch(newest)
    trim()
end

-- How near the way a to b comes to the tail that can be hit; farther than within, or none of it: 1e9.
local function off_tail(a, b, within)
    if newest - oldest < 1 then return 1e9 end
    local top = flown[idx(newest)] + magnitude(head - at[idx(newest)])   -- metres flown up to the quad
    local mid, half = (a + b) * 0.5, magnitude(b - a) * 0.5 + within
    local best = 1e9
    for c = oldest // PIECE, number_of(newest) do
        local p = piece[slot_of(c)]
        if magnitude(p.middle - mid) <= p.radius + half then
            for n = max(oldest, c * PIECE) + 1, min(newest, (c + 1) * PIECE) do
                local i = idx(n)
                if top - flown[i] < SAFE then break end
                best = min(best, apart(a, b, at[idx(n - 1)], at[i]))
            end
        end
    end
    return if best <= within then best else 1e9
end

-- ---- drawing it

local dark, cool, warm = V(0, 0, 0), V(0, 0, 0), V(0, 0, 0)   -- the sides away from the light; from there to its colour; from that to amber

-- Ring n goes into a shape as its row r: its corners if moved, and its colours.
local function row(p, r, n, moved, top)
    local i, base = idx(n), 12 * r
    if moved then
        local x = math.clamp((top - flown[i] - SHOWN) / (SAFE - SHOWN), 0, 1)
        local tip = math.clamp((flown[i] - flown[idx(oldest)]) / TIP, 0, 1)
        local wide = HALF * (0.25 + 0.75 * x * x * (3 - 2 * x)) * (0.04 + 0.96 * tip)
        local corners, ways, c = p.corners, ring[i], at[i]
        local before = c + ways[1] * wide
        local start = before
        for s = 1, SIDES do
            local nxt = if s < SIDES then c + ways[s + 1] * wide else start
            corners[base + 2 * s - 1], corners[base + 2 * s] = before, nxt
            before = nxt
        end
    end
    local hot = 0                      -- 0 to 1: the way on goes by it
    if not live then hot = 1
    elseif ahead < WARN and top - flown[i] >= SAFE then
        hot = math.clamp((WARN - off_step(head, way, at[i])) / (WARN - HIT), 0, 1)
        hot = hot * hot * (3 - 2 * hot)
    end
    local s = ((flown[i] - time.now * RUN) / PULSE) % 1
    local k = 0.8 + 0.2 * (exp(-5 * s) + exp(-5 * (1 - s))) + 0.15 * hot
    local colours, light, body = p.colours.colors, lit[i], cool + warm * hot
    for q = 1, SIDES do
        local l = light[q]
        local v = dark + body * min(1, (l + (1 - l) * 0.55 * hot) * k)   -- (amber stays amber: darkened as much as the rest it would be brown)
        colours[base + 2 * q - 1], colours[base + 2 * q] = v, v
    end
    return hot
end

-- The triangles between rows a and b of a piece.
local FACES = {}
local function faces_of(rows)
    local key = table.concat(rows, " ")
    local f = FACES[key]
    if f then return f end
    f = {}
    for k = 1, #rows, 2 do
        local a0, b0 = 12 * rows[k], 12 * rows[k + 1]
        for s = 1, SIDES do
            local a, b = a0 + 2 * s - 1, b0 + 2 * s - 1
            for _, c in { a, b, a + 1, b, b + 1, a + 1 } do table.insert(f, c) end
        end
    end
    FACES[key] = f
    return f
end

local wants, want_n = {}, 0            -- the steps drawn alone in this picture
local turn = {}                        -- the pieces to be made anew, the most urgent first
local taken = {}                       -- step -> its shape, of those drawn alone

local function draw_single(q, n, top, eye, fade)
    local i, j = idx(n), idx(n - 1)
    row(q, 0, n - 1, true, top)
    row(q, 1, n, true, top)
    local mid = (at[i] + at[j]) * 0.5
    local x = math.clamp((top - (flown[i] + flown[j]) * 0.5 - SHOWN) / (SAFE - SHOWN), 0, 1)
    local thin = min(1, magnitude(mid - eye) / THIN)
    q.shape:change(q.corners, nil, q.colours)
    q.thing.alpha = SOLID * fade * x * x * (3 - 2 * x) * thin * thin
end

local function make(p, top)
    local c = p.number
    local base = c * PIECE
    p.hot = false
    for r = max(0, oldest - base), min(PIECE, newest - base) do
        if p.need[r] and row(p, r, base + r, p.moved, top) > 0 then p.hot = true end
    end
    p.shape:change(p.corners, p.faces, p.colours)
    p.moved, p.seen, p.was_live = false, time.now, live
end

local function draw()
    if newest - oldest < 1 then return end
    local fade = if live then 1 else 1 - (time.now - over_at) / FADE
    if fade <= 0 then forget() return end
    local eye, forward, theme = drone.pos, drone.forward, hud.colors
    dark, cool, warm = theme.dark, theme.after - theme.dark, theme.warn - theme.after
    local top = flown[idx(newest)] + magnitude(head - at[idx(newest)])
    want_n = 0
    table.clear(turn)
    for c = oldest // PIECE, number_of(newest) do
        local p = piece[slot_of(c)]
        local to = p.middle - eye
        local far = magnitude(to) - p.radius
        if far > REACH or dot(to, forward) < -(p.radius + 4) then   -- too far off, or behind
            p.thing.alpha = 0
            continue
        end
        -- Its steps: those that are whole here, the others alone.
        local base = c * PIECE
        local from, last_n = max(oldest, base) + 1, min(newest, base + PIECE)
        local every = if far < 40 then 1 elseif far < 80 then 2 else 4
        if every < p.every and far > 20 * p.every - 3 then every = p.every end   -- (not to and fro at the border)
        local rows, open, mask = {}, nil, tostring(every)
        for n = from, last_n + 1 do
            local whole = n <= last_n
            if whole then
                local behind = top - flown[idx(n)]
                if behind < SHOWN then whole = false
                elseif behind < SAFE or (far < THIN + 1 and off_step(at[idx(n - 1)], at[idx(n)], eye) < THIN) then
                    if want_n < SINGLES then
                        want_n += 1
                        wants[want_n] = n
                        whole = false
                    end
                end
            end
            local r = n - 1 - base     -- the row this step begins at
            if whole then
                if not open then open = r
                elseif r % every == 0 then
                    table.insert(rows, open) table.insert(rows, r)
                    open = r
                end
            elseif open then
                if r > open then table.insert(rows, open) table.insert(rows, r) end
                open = nil
            end
        end
        if #rows == 0 then
            p.thing.alpha = 0
            p.mask = ""
            continue
        end
        mask = table.concat(rows, " ")
        if mask ~= p.mask then
            p.mask, p.every, p.faces, p.moved = mask, every, faces_of(rows), true
            local need = {}
            for _, r in rows do need[r] = true end
            p.need = need
        end
        p.thing.alpha = SOLID * fade * math.clamp((REACH - far) / (0.3 * REACH), 0, 1)
        -- How soon it needs new light: the nearer the sooner, and at once if it is in the way or of another shape.
        local hot = p.hot or p.was_live ~= live or (ahead < WARN and off_step(head, way, p.middle) < p.radius + WARN)
        p.urgent = (time.now - p.seen) * (if far < 30 then 6 elseif far < 80 then 2 else 1) + (if hot then 10 else 0) + (if p.moved then 1000 else 0)
        table.insert(turn, p)
    end
    table.sort(turn, function(a, b) return a.urgent > b.urgent end)
    for k, p in turn do
        if k > FRESH and p.urgent < 1000 then break end
        make(p, top)
    end
    -- Those alone keep their shape for as long as they are.
    table.clear(taken)
    for _, q in single do if q.step then taken[q.step] = q end end
    local keep = {}
    for k = 1, want_n do keep[wants[k]] = true end
    local free = {}
    for _, q in single do
        if not (q.step and keep[q.step]) then
            q.step = nil
            q.thing.alpha = 0
            table.insert(free, q)
        end
    end
    for k = 1, want_n do
        local n = wants[k]
        local q = taken[n]
        if not q then
            q = table.remove(free)
            q.step = n
        end
        draw_single(q, n, top, eye, fade)
    end
end

-- ---- what the game uses

local tail = {}

function tail.start(metres)            -- the things for it: a new flight begins with none
    local place = { at = V(0, 0, 0), facing = 0 }
    for _, all in { piece, single } do
        for _, p in all do p.thing = scene.add(p.shape, { place = place, size = 1, alpha = 0, tint = TINT }) end
    end
    first_length, last = metres, nil
    tail.reset()
end

function tail.reset()                  -- from nothing again, live, as long as it was at first
    forget()
    live, length, ahead = true, first_length, 1e9
end

function tail.grow(metres)
    length = math.clamp(metres, 5, MOST)
    trim()
end

function tail.length() return length end
function tail.in_the_way() return live and ahead < WARN end

-- Is any of it so near to c?
function tail.near(c, metres)
    for k = oldest // PIECE, if newest >= oldest then newest // PIECE else -1 do
        local p = piece[slot_of(k)]
        if p.number == k and magnitude(p.middle - c) < p.radius + metres then
            for n = max(oldest, k * PIECE), min(newest, (k + 1) * PIECE) do
                if magnitude(at[idx(n)] - c) < metres then return true end
            end
        end
    end
    return false
end

-- A picture on. True: it was flown into just now.
function tail.fly(joined)
    local pos, hit = drone.pos, false
    head = pos
    if live then
        if joined and last and off_tail(last, pos, HIT) < HIT then
            live, over_at, hit = false, time.now, true
        else
            if not joined and newest >= oldest and magnitude(pos - at[idx(newest)]) > JUMP then forget() end
            add(pos)
        end
    end
    last = pos
    way = pos + drone.vel * LOOK
    ahead = if live then off_tail(pos, way, WARN) else 1e9
    draw()
    return hit
end

return tail
