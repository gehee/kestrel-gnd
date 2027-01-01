-- The building: its shape, thrown with dice, where it stands, and which of its gaps the way flown goes through or
-- what it runs into. What that is worth is the game's (main.luau), how it is drawn look.luau's.
--
-- It stands on the ground on a grid of bays, one to three storeys high. Its lowest floor is over the ground by what
-- the field asks (field.floor) and more, and under it the walls go down to the ground closed all round, so nothing of
-- it asks for low flying. The floors are level and the foot follows the ground, or is as high as the take-off where
-- the ground is not known.
--
-- What is flown through is worked out here, and not with "gate_" and "hit_" parts: with GPS a gap has to count for
-- its whole bay and a little of the wall beside it (MARGIN), and what counts as that gap is then not a hit as well.
local area = require("area")
local wave = require("wave")
local V = vector.create
local dot, norm = vector.dot, vector.magnitude
local floor, abs, max, min, clamp, pi = math.floor, math.abs, math.max, math.min, math.clamp, math.pi

local b = { up = false, inside = false, lit = nil, gaps = {}, state = "looking" }

local BAY, STOREY = 8, 7
local SIZES = { { 5, 3 }, { 4, 3 }, { 3, 2 } }
local STOREYS = 3
local OVER_LOW = 1.0          -- the lowest floor, over the least the field asks for
local PLINTH = 0.5            -- the least of the closed foot, however near the ground is
local HOME = 30               -- its nearest corner from the take-off
local MARGIN = 1.5            -- the GPS is not exact: so far beside a gap still counts for it
local DIVE_S = 8              -- from the roof down through every floor's hole
local LOOK_S = 2              -- no room: looked for again
local SETTLED = 0.15          -- the foot this near to the ground is left;
local CREEP, CREEP_LEAST, CREEP_MOST = 0.01, 0.1, 0.6    -- else, seen, it goes there by so much of its distance a second
local LIFT = 0.3              -- too near to the ground by more: up with it, once it is not seen
local MOST_RISE = 20
local SEE_AROUND = 15         -- nearer than this it may be in the picture at any moment
local UNDER = 2               -- its walls go on so far into the ground
local FASTEST, SLACK, GAP_S = 80, 2, 0.3     -- steps farther apart than this are not one path flown
b.BAY, b.STOREY = BAY, STOREY
b.WINDOW, b.WINDOW_HIGH, b.INSET = 6, 4.5, 0.35

-- The faces: 1 front (towards the take-off), 2 back, 3 left end, 4 right end; 5: a floor or the roof.
local SLAB = 5
b.SLAB = SLAB
local WALL = { "FRONT", "BACK", "LEFT END", "RIGHT END" }

local last_at = V(1e9, 1e9, 0)               -- where the last one stood: the next goes somewhere else
local look_at = 0
local flown = {}                             -- where the quad has been, in columns of 8 m
local ground, foot, found = { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, false      -- the ground at its corners over the take-off, and as it stands on it
local asked = 0
local shaft_i, shaft_j = 0, 0
local dive_next, dive_from = -1, 0
local pull_at = -math.huge
local was, was_at = nil, 0

local function way_of(v) return math.atan2(v.x, v.y) end        -- the compass's way, radians
local function along(a) return V(math.sin(a), math.cos(a), 0) end
local function wrap(a) return (a + pi) % (2 * pi) - pi end
local function flat(v) return V(v.x, v.y, 0) end
local function cell(p) return floor(p.x / 8) * 4096 + floor(p.y / 8) end

function b.bays(face) return if face <= 2 then b.nx else b.ny end
-- A place in it: along its front, into it, over its lowest floor.
function b.world(p) return b.o + b.u * p.x + b.v * p.y + V(0, 0, p.z) end
function b.own(p)
    local d = p - b.o
    return V(dot(d, b.u), dot(d, b.v), d.z)
end
-- A place on one of its walls, in its own axes: along the wall, and over the lowest floor.
function b.on(face, s, h)
    if face == 1 then return V(s, 0, h) elseif face == 2 then return V(s, b.depth, h) elseif face == 3 then return V(0, s, h) end
    return V(b.length, s, h)
end
function b.middle(g)
    if g.face == SLAB then return V((g.i + 0.5) * BAY, (g.j + 0.5) * BAY, g.level * STOREY) end
    return b.on(g.face, (g.i + 0.5) * BAY, (g.level + 0.5) * STOREY)
end
-- Where the ground is under it, as it stands on it, over its lowest floor (so below 0).
function b.foot(x, y)
    local p, q = clamp(x / b.length, 0, 1), clamp(y / b.depth, 0, 1)
    local h = (foot[1] * (1 - p) + foot[2] * p) * (1 - q) + (foot[3] * (1 - p) + foot[4] * p) * q
    return min(h - b.base, -PLINTH)
end
function b.where(g)
    if g.face == SLAB then return if g.level == b.n then "IN THE ROOF" else `IN FLOOR {g.level + 1}` end
    return `{WALL[g.face]}, FLOOR {g.level + 1}`
end
local function id_of(face, level, i, j) return face * 512 + level * 64 + i * 8 + j end

-- ---- its shape

local function throw()
    local wall, slab, nx, ny, n = {}, {}, b.nx, b.ny, b.n
    for w = 1, 4 do
        wall[w] = {}
        for k = 0, n - 1 do
            wall[w][k] = {}
            local any = false
            for i = 0, b.bays(w) - 1 do
                local r = rng.unit()
                wall[w][k][i] = if r < 0.42 then "window" elseif r < 0.62 then "open" else "solid"
                any = any or r < 0.62
            end
            -- On every storey a way in from the front and a way out at the back, and one at each end.
            if not any then wall[w][k][rng.int(0, b.bays(w) - 1)] = "window" end
        end
    end
    for l = 0, n do
        slab[l] = {}
        for i = 0, nx - 1 do slab[l][i] = {} end
    end
    -- The shaft: a hole in the roof and in every floor under it but the lowest, one over the other.
    shaft_i = if nx >= 3 then rng.int(1, nx - 2) else rng.int(0, nx - 1)
    shaft_j = if ny >= 3 then 1 else rng.int(0, ny - 1)
    for l = 1, n do slab[l][shaft_i][shaft_j] = true end
    -- And one more somewhere else in the roof, and in a floor: a skylight, a floor fallen in.
    for l = n, max(1, n - 1), -1 do
        for _ = 1, 8 do
            local i, j = rng.int(0, nx - 1), rng.int(0, ny - 1)
            if abs(i - shaft_i) + abs(j - shaft_j) >= 2 and not slab[min(n, l + 1)][i][j] then
                slab[l][i][j] = true
                break
            end
        end
    end
    b.wall, b.slab, b.gaps = wall, slab, {}
    local function gap(face, level, i, j) table.insert(b.gaps, { id = id_of(face, level, i, j), face = face, level = level, i = i, j = j }) end
    for w = 1, 4 do
        for k = 0, n - 1 do for i = 0, b.bays(w) - 1 do if wall[w][k][i] ~= "solid" then gap(w, k, i, 0) end end end
    end
    for l = 1, n do
        for i = 0, nx - 1 do for j = 0, ny - 1 do if slab[l][i][j] then gap(SLAB, l, i, j) end end end
    end
end

-- A gap's storey is as high over the ground as anything put up has to be.
local function clear(g) return b.base + g.level * STOREY - max(ground[1], ground[2], ground[3], ground[4]) >= field.floor - 1e-6 end

-- Another gap is the lit one: not the same, and rather in another wall or on another storey. first: seen from the take-off.
function b.light(first)
    local old, pick, seen = b.lit, nil, 0
    for pass = 0, 2 do
        if pick then break end
        for _, g in b.gaps do
            if (old and g.id == old.id) or not clear(g) then continue end
            if pass == 0 and first and g.face ~= 1 then continue end
            if pass == 0 and not first and old and g.face == old.face then continue end
            if pass == 1 and old and g.face == old.face and g.level == old.level then continue end
            seen += 1
            if rng.int(1, seen) == 1 then pick = g end
        end
    end
    b.lit = pick
end

-- ---- where it stands

local function corner(k) return b.o + b.u * (if k % 2 == 0 then b.length else 0) + b.v * (if k > 2 then b.depth else 0) end

-- The ground at its corners, over the take-off. Not known there now, it is as it was last found.
local function survey()
    local now, any = {}, false
    for k = 1, 4 do
        now[k] = clamp(field.ground(corner(k)), -MOST_RISE, MOST_RISE)
        any = any or now[k] ~= 0
    end
    if any then ground, found = now, true end
end

local function out_of_home(p) return norm(flat(p - field.home)) end

local function put()
    if field.indoor then b.state = "indoors"; return false end
    local least = field.floor + OVER_LOW
    if field.top - least < STOREY then b.state = "low"; return false end
    b.state = "looking"
    area.look()
    local me = drone.pos
    local ahead = if drone.ground_speed > 3 then way_of(drone.vel) else way_of(drone.forward)
    local best, at, size = -math.huge, nil, nil
    for _, try in SIZES do
        local half = norm(V(try[1] * BAY, try[2] * BAY, 0)) / 2         -- whichever way it is turned
        local near, far = 45 + half, 75 + half
        if field.bounded then
            for _, c in area.spots(half + area.FENCE, HOME + half, 60) do
                local d = norm(flat(c - me))
                local q = (if flown[cell(c)] then 1 else 0) + (if area.clear(me, c) then 1.5 else 0) + rng.unit() - abs(wrap(way_of(c - me) - ahead))
                    - max(0, near - d) / 15 - max(0, d - far) / 30 - (if norm(flat(c - last_at)) < 15 then 3 else 0)
                if q > best then best, at = q, c end
            end
        else
            for i = 1, 60 do
                local off = rng.range(-1, 1) * (if i <= 30 then pi / 3 else pi)
                local c = me + along(ahead + off) * rng.range(near, far)
                if out_of_home(c) > field.radius - half - 5 or out_of_home(c) < HOME + half then continue end
                local q = (if flown[cell(c)] then 3 else 0) - abs(off) + rng.unit()
                if q > best then best, at = q, c end
            end
        end
        if at then size = try; break end
    end
    b.no_room = not at and field.bounded
    if not at then return false end
    b.nx, b.ny = size[1], size[2]
    b.length, b.depth = b.nx * BAY, b.ny * BAY
    -- Its long side to the take-off, so that its front is what is seen from there.
    local out = way_of(at - field.home)
    b.u, b.v = along(out + pi / 2), along(out)
    b.facing = math.deg(out)
    b.o = flat(at) - b.u * (b.length / 2) - b.v * (b.depth / 2)
    -- Over the highest ground under it, as far as that is known and there is room for a storey.
    local rise = field.ground(at)
    for k = 1, 4 do rise = max(rise, field.ground(corner(k))) end
    b.base = least + max(0, min(rise, field.top - least - STOREY))
    b.n = clamp(floor((field.top - b.base) / STOREY + 1e-9), 1, STOREYS)
    b.height = b.n * STOREY
    b.o += V(0, 0, field.home.z + b.base)
    ground, found = { 0, 0, 0, 0 }, false
    survey()
    foot = table.clone(ground)
    throw()
    b.lit, last_at, dive_next = nil, at, -1
    b.up, b.state = true, "up"
    b.made = (b.made or 0) + 1               -- (look: another one)
    b.stands = (b.stands or 0) + 1           -- (look: its foot is another)
    local low = b.o.z - b.base + min(foot[1], foot[2], foot[3], foot[4])
    wave.put(b.world(V(b.length / 2, b.depth / 2, 0)), norm(V(b.length, b.depth, 0)) / 2, low, b.o.z + b.height)
    return true
end

-- All of it is behind the camera, and not so near that a turn has it in the picture at once.
local function unseen()
    local low = min(0, min(foot[1], foot[2], foot[3], foot[4]) - b.base) - UNDER
    local to = b.world(V(b.length / 2, b.depth / 2, (b.height + low) / 2)) - drone.pos
    local r, d = norm(V(b.length, b.depth, b.height - low)) / 2, norm(to)
    if d < r + SEE_AROUND then return false end
    return math.acos(clamp(dot(to, drone.forward) / d, -1, 1)) - math.asin(r / d) > math.rad(95)
end

-- The ground under it is known better now. Its foot goes there: at once while nobody sees it, else so slowly that it
-- is not seen to move. Its floors stay where they are, but for one case: ground found to be so high that they are too
-- near to it. Then all of it goes up, unseen, and until then no gap that is too low is the lit one.
local function settle(dt)
    if time.now - asked > 0.2 then
        asked = time.now
        survey()
    end
    if found then
        local most, hidden = 0, unseen()
        for k = 1, 4 do most = max(most, abs(ground[k] - foot[k])) end
        if most > SETTLED then
            local off = max(0, norm(b.world(V(b.length / 2, b.depth / 2, b.height / 2)) - drone.pos) - b.length / 2)
            local k = if hidden then 1 else min(1, clamp(CREEP * off, CREEP_LEAST, CREEP_MOST) * dt / most)
            for i = 1, 4 do foot[i] += (ground[i] - foot[i]) * k end
            b.stands += 1
        end
        if hidden then
            local up = min(field.floor + OVER_LOW + max(ground[1], ground[2], ground[3], ground[4]), field.top - b.height) - b.base
            if up > LIFT then
                b.base += up
                b.o += V(0, 0, up)
                b.stands += 1
            end
        end
    end
    if not b.lit or not clear(b.lit) then b.light(false) end
end

-- ---- the way flown

local function strike(told, face, level, i, j)
    dive_next = -1
    told.hit(if face ~= SLAB then "wall" elseif level == b.n then "roof" else "floor", { face = face, level = level, i = i, j = j })
end

-- Through a wall's or a floor's plane, p and q metres into this bay of it.
local function crossed(told, face, level, i, j, p, q, down, t)
    -- Through what: this bay if it is open, or the open one beside it if that is within the GPS's margin.
    local open
    if face == SLAB then
        local s = b.slab[level]
        open = s[i][j]
        if not open and level > 0 then
            if p < MARGIN and i > 0 and s[i - 1][j] then i -= 1; open = true
            elseif p > BAY - MARGIN and i + 1 < b.nx and s[i + 1][j] then i += 1; open = true
            elseif q < MARGIN and j > 0 and s[i][j - 1] then j -= 1; open = true
            elseif q > BAY - MARGIN and j + 1 < b.ny and s[i][j + 1] then j += 1; open = true end
        end
    else
        local w = b.wall[face]
        open = w[level][i] ~= "solid"
        if not open then
            if p < MARGIN and i > 0 and w[level][i - 1] ~= "solid" then i -= 1; open = true
            elseif p > BAY - MARGIN and i + 1 < b.bays(face) and w[level][i + 1] ~= "solid" then i += 1; open = true
            elseif q < MARGIN and level > 0 and w[level - 1][i] ~= "solid" then level -= 1; open = true
            elseif q > STOREY - MARGIN and level + 1 < b.n and w[level + 1][i] ~= "solid" then level += 1; open = true end
        end
    end
    if not open then strike(told, face, level, i, j); return end
    -- Down the shaft: the roof's hole, then every floor's under it.
    local dived = false
    if face == SLAB and i == shaft_i and j == shaft_j and down then
        if level == b.n then
            dive_next, dive_from = b.n - 1, t
        elseif level == dive_next and t - dive_from <= DIVE_S then
            dive_next -= 1
            dived = dive_next == 0
        else
            dive_next = -1
        end
        if b.n == 1 then dive_next = -1 end      -- (one storey: no floor under the roof to dive to)
    elseif face ~= SLAB or not down then
        dive_next = -1
    end
    if dived then dive_next = -1 end
    local id = id_of(face, level, i, j)
    told.pass({ id = id, lit = b.lit ~= nil and b.lit.id == id, dive = dived })
end

local function watch(told, from, from_t)
    local here = drone.pos
    if wave.seen(here) < 1 then b.inside = false; dive_next = -1; return end      -- (it is still coming up here)
    local L, D, H = b.length, b.depth, b.height
    local p, q = b.own(from), b.own(here)
    local dt = time.now - from_t
    local function cut(x, y, at) return (x < at) ~= (y < at) and x ~= y end
    for w = 1, 4 do
        local ends = w >= 3
        local at = if w == 2 then D elseif w == 4 then L else 0
        local x, y = if ends then p.x else p.y, if ends then q.x else q.y
        if not cut(x, y, at) then continue end
        local k = (at - x) / (y - x)
        local m = p + (q - p) * k
        local s, h, len = if ends then m.y else m.x, m.z, if ends then D else L
        if s < 0 or s > len or h > H then continue end
        local i, l = min(b.bays(w) - 1, floor(s / BAY)), min(b.n - 1, floor(h / STOREY))
        if h < 0 then       -- under its lowest floor it is closed all round (just under an open bay may be the height's error: nothing)
            local below = h < b.foot(if w == 4 then L elseif ends then 0 else s, if w == 2 then D elseif ends then s else 0)
            if not below and (h < -MARGIN or b.wall[w][0][i] == "solid") then strike(told, w, -1, i, 0) end
            continue
        end
        crossed(told, w, l, i, 0, s - i * BAY, h - l * STOREY, false, from_t + dt * k)
    end
    for l = 0, b.n do
        if not cut(p.z, q.z, l * STOREY) then continue end
        local k = (l * STOREY - p.z) / (q.z - p.z)
        local m = p + (q - p) * k
        if m.x < 0 or m.x > L or m.y < 0 or m.y > D then continue end
        local i, j = min(b.nx - 1, floor(m.x / BAY)), min(b.ny - 1, floor(m.y / BAY))
        crossed(told, SLAB, l, i, j, m.x - i * BAY, m.y - j * BAY, q.z < p.z, from_t + dt * k)
    end
    local over = q.x >= 0 and q.x <= L and q.y >= 0 and q.y <= D
    b.inside = over and q.z >= 0 and q.z <= H
    -- Over its lowest floor and falling so fast that levelling out (half a second to start, then 1.5 g) ends under it.
    local sink = -drone.vel.z
    if over and q.z > 0 and sink > 4 and q.z - sink * 0.5 - sink * sink / (2 * 1.5 * 9.81) < 0 then pull_at = time.now end
end

-- Sinking so fast that levelling out ends under its lowest floor.
function b.pull_out() return b.up and time.now - pull_at < 0.5 end

function b.none()
    b.up, b.inside, b.lit, b.no_room, b.state = false, false, nil, false, "looking"
    dive_next, pull_at, look_at, was = -1, -math.huge, 0, nil
    wave.none()
end

-- In every picture. told.pass(gap): through a gap of it; told.hit("wall" | "floor" | "roof", which): through what is not open.
-- Told as it is found: the lit gap may be another before the next is looked at.
-- ready: all of it is made, so that it can come up.
function b.step(dt, told, ready)
    local here, t = drone.pos, time.now
    local from, from_t = here, t
    if was and t - was_at <= GAP_S and norm(here - was) <= FASTEST * (t - was_at) + SLACK then from, from_t = was, was_at end
    was, was_at = here, t
    flown[cell(here)] = true
    if b.up then
        settle(dt)
        watch(told, from, from_t)
    elseif not field.far and t >= look_at then
        if put() then b.light(true) else look_at = t + LOOK_S end
    end
    wave.step(ready)
end

return b
