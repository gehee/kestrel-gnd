-- How the building is drawn: dark walls and floors with some of the picture left in them, and their edges in light.
--
-- All of it is made here from what the dice threw, as shapes in the building's own axes. A shape is sent to the
-- graphics chip when it changes, and that is only while the building comes up, when the pilot goes from one side of a
-- wall to the other, and when more is known of the ground.
--
-- What is seen through has to be drawn from the back to the front. The goggles draw things by how far their middles
-- are, and of two as far the one added first later. So every shape here reaches as far as the others (two far
-- corners, below): their middles are one, and the order is the one they are added in.
local b = require("building")
local wave = require("wave")
local V = vector.create
local norm, cross, unit = vector.magnitude, vector.cross, vector.normalize
local max, min, clamp, abs, floor = math.max, math.min, math.clamp, math.abs, math.floor

local look = {}

-- How dark its walls are: from afar the ones between the pilot and it, and the ones behind those; from inside all of
-- them; and its floors.
local NEAR_WALL, IN_WALL, BACK_WALL, FLOOR_IN, FLOOR_OUT = 0.62, 0.55, 0.38, 0.42, 0.24
local EASE = 12               -- from the one to the other over the last metres to it
local UNDER, FADE = 1, 1      -- its walls go on into the ground, which may be lower than thought; then fade
local FOOTING = 0.6           -- the line over the one where it meets the ground
local PX = 1 / 733            -- a point of the picture, 1 m away (1920 wide, 150 degrees)
local PIECES = 350            -- given anew in one picture while it comes up
local BAY, STOREY, SLAB = b.BAY, b.STOREY, b.SLAB

-- Where walls and floors are cut into smaller pieces, as the lens bends them; their lines are cut there too.
local ALONG, UP, FLAT = { 0, 1, 3, 5, 7, 8 }, { 0, 1.25, 3.5, 5.75, 7 }, { 0, 8 / 3, 16 / 3, 8 }

-- A line is a tube of three sides. From afar it is made wider, so that it is never thinner than about a point of the
-- picture, and from near by thinner. wide: half its width in metres, the least and the most for each metre it is away.
local line = assets.shader({
    shape = [[
        vec3 shape(vec3 pos, vec3 normal, float time) {
            float far = length(pos - eye);
            return pos + normal * (clamp(wide.x, far * wide.y, far * wide.z) - wide.x);
        }
    ]],
    reach = 3,
    values = { eye = V(0, 0, 0), wide = V(0.03, 0.001, 0.003) },
})
local function width(r, least, most) return V(r, least * PX, most * PX) end
local MAIN, DARK, FINE, HAIR, POST = width(0.05, 1, 4), width(0.1, 1.8, 6), width(0.03, 0.65, 2.5), width(0.02, 0.5, 1.5), width(0.06, 0.7, 3.5)
local LIT, LIT_DARK = width(0.1, 1.5, 7.5), width(0.18, 2.5, 11)

-- ---- shapes

local ONE = { V(0, 0, 0), V(0.01, 0, 0), V(0, 0, 0.01) }
local shapes = {}
-- kind: "face", "line", or "rim": the dark round a line, of which only the far side is drawn, so that the line lies on
-- it. much: how much of the picture it covers. It is made of pieces, each with its middle: four corners of a wall,
-- three round a line; the first three corners are no piece (far_lo, far_hi).
local function shape(kind, much, wide)
    local s = { kind = kind, much = much, wide = wide, size = if kind == "face" then 4 else 3, corners = {}, faces = {}, mids = {}, color = V(1, 1, 1), drawn = "" }
    s.mesh = assets.mesh(ONE, { 1, 2, 3 }, { smooth = true, unlit = true, one_side = kind ~= "face" })
    table.insert(shapes, s)
    return s
end
local far_lo, far_hi = V(0, 0, 0), V(1, 1, 1)
local function empty(s, color)
    s.corners, s.faces, s.mids, s.color, s.ways = { far_lo, far_hi, far_lo }, { 1, 2, 3 }, {}, color, nil
    s.drawn = ""
end

local function patch(s, us, vs, place)
    local c, f = s.corners, s.faces
    for j = 1, #vs - 1 do
        for i = 1, #us - 1 do
            local p, q, r, t = place(us[i], vs[j]), place(us[i + 1], vs[j]), place(us[i + 1], vs[j + 1]), place(us[i], vs[j + 1])
            local n = #c
            c[n + 1], c[n + 2], c[n + 3], c[n + 4] = p, q, r, t
            table.insert(s.mids, (p + q + r + t) / 4)
            for _, k in { 1, 2, 3, 1, 3, 4 } do table.insert(f, n + k) end
        end
    end
end

-- A line through these places.
local function tube(s, way)
    local c, f, r = s.corners, s.faces, s.wide.x
    local on = unit(way[#way] - way[1])
    local x = unit(cross(on, if abs(on.z) > 0.9 then V(1, 0, 0) else V(0, 0, 1)))
    local y = cross(on, x)
    if s.kind == "rim" then y = -y end
    local at = #c
    for i, p in way do
        table.insert(s.mids, p)
        for q = 0, 2 do
            local a = 2 * math.pi * q / 3 + 0.5
            table.insert(c, p + (x * math.cos(a) + y * math.sin(a)) * r)
        end
        if i > 1 then
            local m = at + 3 * (i - 2)
            for q = 1, 3 do
                local n = q % 3 + 1
                for _, z in { m + q, m + n, m + n + 3, m + q, m + n + 3, m + q + 3 } do table.insert(f, z) end
            end
        end
    end
end
local function through(from, cuts, place)
    local way = {}
    for i, u in cuts do way[i] = place(from + u) end
    return way
end
-- The four sides of an opening: from u0 to u1 and v0 to v1, cut where the wall round it is.
local function frame(s, us, vs, place)
    local n, m = #us, #vs
    tube(s, through(0, us, function(u) return place(u, vs[1]) end))
    tube(s, through(0, us, function(u) return place(u, vs[m]) end))
    tube(s, through(0, vs, function(v) return place(us[1], v) end))
    tube(s, through(0, vs, function(v) return place(us[n], v) end))
end

-- An opening as it is in its bay: where it is cut each way, and its places.
local function opening(g)
    if g.face == SLAB then
        local cuts = { b.INSET, 3, 5, BAY - b.INSET }
        return cuts, cuts, function(u, v) return V(g.i * BAY + u, g.j * BAY + v, g.level * STOREY) end
    end
    local place = function(u, v) return b.on(g.face, g.i * BAY + u, g.level * STOREY + v) end
    if b.wall[g.face][g.level][g.i] == "window" then return { 1, 3, 5, 7 }, { 1.25, 3.5, 5.75 }, place end
    return { b.INSET, 3, 5, BAY - b.INSET }, { b.INSET, 3.5, STOREY - b.INSET }, place
end

-- What of a wall's bay is wall.
local function wall_bay(s, face, level, i)
    local kind = b.wall[face][level][i]
    if kind == "open" then return end
    local function place(u, v) return b.on(face, i * BAY + u, level * STOREY + v) end
    if kind == "solid" then patch(s, ALONG, UP, place); return end
    patch(s, { 0, 1 }, UP, place)
    patch(s, { 7, 8 }, UP, place)
    patch(s, { 1, 3, 5, 7 }, { 0, 1.25 }, place)
    patch(s, { 1, 3, 5, 7 }, { 5.75, 7 }, place)
end
local function slab_bay(s, level, i, j)
    patch(s, FLAT, FLAT, function(u, v) return V(i * BAY + u, j * BAY + v, level * STOREY) end)
end
local function foot_at(face, s)
    return b.foot(if face == 4 then b.length elseif face == 3 then 0 else s, if face == 2 then b.depth elseif face == 1 then 0 else s)
end
-- Down to the ground and a little into it; low: the last of it, of which less is left.
local function foot_bay(s, face, i, low)
    patch(s, ALONG, if low then { 0, 1 } else { 0, 1, 2 }, function(u, v)
        local under = foot_at(face, i * BAY + u) - UNDER
        return b.on(face, i * BAY + u, if low then under - FADE * v else under * v / 2)
    end)
end

local wall, wall_lines, slab, slab_lines, slab_frames = {}, {}, {}, {}, {}
for w = 1, 4 do wall[w], wall_lines[w] = shape("face", 1), shape("line", 0.7, FINE) end
for l = 0, 3 do slab[l], slab_lines[l], slab_frames[l] = shape("face", 1), shape("line", 0.3, HAIR), shape("line", 0.75, FINE) end
local posts = shape("line", 0.7, POST)
-- Its edges with the light of what is before it, and of what is behind; its foot, seen from outside only.
local edges, edges_dark, back_edges, back_dark = shape("line", 0.95, MAIN), shape("rim", 0.5, DARK), shape("line", 0.95, MAIN), shape("rim", 0.5, DARK)
local foot, foot_low, foot_lines = shape("face", 1), shape("face", 0.4), shape("line", 0.6, FINE)
-- The lit gap over all of it, and what was run into.
local lit_pane, lit_frame, lit_dark, struck = shape("face", 1), shape("line", 1, LIT), shape("rim", 1, LIT_DARK), shape("face", 1)

-- A small open diamond where it will come up.
local diamond = nil
do
    local c, f, col = {}, {}, {}
    for pass = 0, 1 do
        local half = if pass == 0 then 0.25 else 0.125         -- half a stroke, the corner's distance being 1
        for q = 0, 3 do
            local way = V(math.sin(q * math.pi / 2), pass * 0.02, math.cos(q * math.pi / 2))
            local on = V(way.x, 0, way.z)
            for _, r in { 1 - half, 1 + half } do
                table.insert(c, on * r + V(0, way.y, 0))
                table.insert(col, if pass == 0 then V(0, 0, 0) else V(1, 1, 1))
            end
            local m, n = 8 * pass + 2 * q, 8 * pass + 2 * ((q + 1) % 4)
            for _, z in { m + 1, m + 2, n + 2, m + 1, n + 2, n + 1 } do table.insert(f, z) end
        end
    end
    diamond = assets.mesh(c, f, { colors = col, unlit = true })
end

-- ---- its colours: nearly the dark under the HUD's light, each way round a little different, as the day has it

local colors = {}
local function mix(p, q, k) return p + (q - p) * k end
local function theme()
    local c = hud.colors
    if c.next == colors.next and c.after == colors.after and c.dark == colors.dark and c.quiet == colors.quiet then return false end
    colors = { next = c.next, after = c.after, dark = c.dark, quiet = c.quiet, warn = c.warn }
    colors.front, colors.side, colors.flat = mix(c.dark, c.after, 0.07), mix(c.dark, c.after, 0.01), mix(c.dark, c.after, 0.12)
    return true
end

-- ---- what it is made of

local before = { false, false, false, false }         -- which walls are between the pilot and it
local above = false                                   -- the pilot is over the roof

-- Its foot, and its edges, each where two sides of it meet: with the ones behind, or, one of the two being before it, with those.
local function make_outside()
    for _, s in { foot, foot_low } do empty(s, colors.side) end
    for _, s in { edges, back_edges, foot_lines } do empty(s, colors.after) end
    for _, s in { edges_dark, back_dark } do empty(s, colors.dark) end
    local function edge(now, way)
        tube(if now then edges else back_edges, way)
        tube(if now then edges_dark else back_dark, way)
    end
    for k, turn in { { 1, 3 }, { 1, 4 }, { 2, 3 }, { 2, 4 } } do
        local x, y = if turn[2] == 4 then b.length else 0, if turn[1] == 2 then b.depth else 0
        local now = before[turn[1]] or before[turn[2]]
        for l = 0, b.n - 1 do edge(now, through(l * STOREY, UP, function(h) return V(x, y, h) end)) end
        if now then
            local low = b.foot(x, y)
            edge(now, { V(x, y, 0), V(x, y, low / 2), V(x, y, low) })
        end
    end
    for w = 1, 4 do
        local long = b.bays(w) * BAY
        local footing = max(foot_at(w, 0), foot_at(w, long)) < -2 * FOOTING
        for i = 0, b.bays(w) - 1 do
            local from = i * BAY
            edge(before[w] or above, through(from, ALONG, function(s) return b.on(w, s, b.height) end))
            tube(if before[w] then foot_lines else back_edges, through(from, ALONG, function(s) return b.on(w, s, 0) end))
            if not before[w] then continue end
            foot_bay(foot, w, i, false)
            foot_bay(foot_low, w, i, true)
            if i > 0 then
                local low = foot_at(w, from)
                tube(foot_lines, { b.on(w, from, 0), b.on(w, from, low / 2), b.on(w, from, low) })
            end
            -- Where it meets the ground: the line, and its footing over it.
            edge(true, through(from, ALONG, function(s) return b.on(w, s, foot_at(w, s)) end))
            if footing then tube(foot_lines, through(from, ALONG, function(s) return b.on(w, s, foot_at(w, s) + FOOTING) end)) end
        end
    end
end

-- All of it is a lot of work at once: a piece in each picture, while the pilot still sees the sign (look.ready).
local function make_wall(w)
    empty(wall[w], if w <= 2 then colors.front else colors.side)
    empty(wall_lines[w], colors.after)
    for l = 0, b.n - 1 do
        for i = 0, b.bays(w) - 1 do
            wall_bay(wall[w], w, l, i)
            if i > 0 then tube(wall_lines[w], through(l * STOREY, UP, function(h) return b.on(w, i * BAY, h) end)) end
            if l > 0 then tube(wall_lines[w], through(i * BAY, ALONG, function(s) return b.on(w, s, l * STOREY) end)) end
        end
    end
    for _, g in b.gaps do
        if g.face == w then
            local us, vs, place = opening(g)
            frame(wall_lines[w], us, vs, place)
        end
    end
end
local function make_slab(l)
    empty(slab[l], colors.flat)
    empty(slab_lines[l], colors.after)
    empty(slab_frames[l], colors.after)
    if l > b.n then return end
    for i = 0, b.nx - 1 do
        for j = 0, b.ny - 1 do
            if not b.slab[l][i][j] then slab_bay(slab[l], l, i, j) end
            if i > 0 then tube(slab_lines[l], through(j * BAY, FLAT, function(y) return V(i * BAY, y, l * STOREY) end)) end
            if j > 0 then tube(slab_lines[l], through(i * BAY, FLAT, function(x) return V(x, j * BAY, l * STOREY) end)) end
        end
    end
    for _, g in b.gaps do
        if g.face == SLAB and g.level == l then
            local us, vs, place = opening(g)
            frame(slab_frames[l], us, vs, place)
        end
    end
end
local function make_posts()
    empty(posts, colors.quiet)
    for i = 1, b.nx - 1 do
        for j = 1, b.ny - 1 do
            for l = 0, b.n - 1 do tube(posts, through(l * STOREY, UP, function(h) return V(i * BAY, j * BAY, h) end)) end
        end
    end
end
local jobs = {}
local function make()
    far_lo, far_hi = V(-1, -1, -60), V(b.length + 1, b.depth + 1, b.height + 60)
    for _, s in shapes do empty(s, V(0, 0, 0)) end
    jobs = { make_outside, make_posts }
    for l = 0, 3 do table.insert(jobs, function() make_slab(l) end) end
    for w = 1, 4 do table.insert(jobs, function() make_wall(w) end) end
end
function look.ready() return #jobs == 0 end

-- ---- as it is now: what the front has not reached is not there (wave.luau)

-- Gives a shape's corners to the goggles as they are now: where the front is, each piece of a wall grows into its place,
-- in the front's light, and each line from nothing. How many pieces it was; 0: there was nothing new in it.
local function give(s)
    local state = wave.state()
    local now = "whole"
    if state == "waiting" then now = "none"
    elseif state == "running" then
        if not s.ways then
            local ways, lo, hi = table.create(#s.mids), math.huge, -math.huge
            for i, m in s.mids do
                local w = wave.along(b.world(m))
                ways[i], lo, hi = w, min(lo, w), max(hi, w)
            end
            s.ways, s.lo, s.hi = ways, lo, hi
        end
        local way = wave.way()
        now = if way <= s.lo then "none" elseif way - s.hi >= wave.whole() then "whole" else "coming"
    end
    if now == s.drawn and now ~= "coming" then return 0 end
    s.drawn = now
    local corners, color, size = s.corners, s.color, s.size
    if now == "whole" then
        s.mesh:change(corners, s.faces, { colors = table.create(#corners, color) })
        return #s.mids
    elseif now == "none" then
        s.mesh:change({ far_lo, far_hi, far_lo }, { 1, 2, 3 }, { colors = table.create(3, color) })
        return 1
    end
    local way, ways, eye, light, face = wave.way(), s.ways, b.own(drone.pos), colors.next, s.kind == "face"
    local whole, look_at = wave.whole(), wave.look
    local at, col = { far_lo, far_hi, far_lo }, { color, color, color }
    local faces, n, old = {}, 3, s.faces
    -- (what is not there yet is left out)
    local shift = table.create(#ways)
    for i, m in s.mids do
        local passed, first = way - ways[i], 3 + size * (i - 1)
        if passed <= 0 then continue end
        shift[i] = n - first
        if passed >= whole then
            for q = 1, size do at[n + q], col[n + q] = corners[first + q], color end
        else
            local seen, glow, under = look_at(passed, norm(m - eye))
            local grown, tint = if face then math.sqrt(seen) else min(1, seen + glow), if face and glow > 0 then mix(color, light, 0.75 * glow) else color
            local to = m - V(0, 0, under)
            for q = 1, size do at[n + q], col[n + q] = to + (corners[first + q] - m) * grown, tint end
        end
        n += size
    end
    local k = 0
    for i = 4, #old, 3 do
        local x, y, z = old[i], old[i + 1], old[i + 2]
        local p, q, r = shift[(x - 4) // size + 1], shift[(y - 4) // size + 1], shift[(z - 4) // size + 1]
        if p and q and r then
            faces[k + 1], faces[k + 2], faces[k + 3] = x + p, y + q, z + r
            k += 3
        end
    end
    faces[k + 1], faces[k + 2], faces[k + 3] = 1, 2, 3
    s.mesh:change(at, faces, { colors = col })
    return #s.mids
end
local turn = 0
local function give_some()
    local left = PIECES
    for _ = 1, #shapes do
        turn = turn % #shapes + 1
        local s = shapes[turn]
        if #s.mids > 0 then left -= give(s) end
        if left <= 0 then return end
    end
end

-- ---- things

local up = nil                 -- the things of the building in the order they are added, each { thing, shape, how much }
local order = ""
local mark, goal = nil, nil
local over = {}                -- what lies over all of it: by its shape
local lit_id, hit, hit_at = nil, nil, -math.huge
local made, stood, stood_at = 0, 0, 0

function look.start()
    up, order, mark, goal, over = nil, "", nil, nil, {}
    lit_id, hit, hit_at = nil, nil, -math.huge
end

function look.hit(which) hit, hit_at = which, time.now end

-- What is before it and what behind, and which floor is the farthest: the things in their order, those drawn last first.
local function put_up(eye)
    local slabs = {}
    for l = 0, b.n do table.insert(slabs, l) end
    table.sort(slabs, function(p, q)
        local x, y = abs(eye.z - p * STOREY), abs(eye.z - q * STOREY)
        return if x == y then p < q else x < y
    end)
    if above then table.remove(slabs, table.find(slabs, b.n)); table.insert(slabs, 1, b.n) end
    local now = `{b.made} {before[1]} {before[2]} {before[3]} {before[4]} {above} {table.concat(slabs, " ")}`
    if up and now == order then return end
    order = now
    if up then for _, u in up do u.thing:remove() end end
    up = {}
    local function add(s, role)
        if #s.mids == 0 then return end
        table.insert(up, { role = role, shape = s, thing = scene.add(s.mesh, {
            place = { at = b.o, facing = b.facing }, solid = false, material = if s.kind == "face" then nil else line,
        }) })
    end
    add(foot, "near"); add(foot_low, "near")
    for w = 1, 4 do if before[w] then add(wall[w], "near") end end
    for _, l in slabs do add(slab[l], if above and l == b.n then "near" else "floor") end
    for w = 1, 4 do if not before[w] then add(wall[w], "back") end end
    -- (the lines before all of that: they stand out of their walls a little, and what is nearer is drawn over them)
    for w = 1, 4 do add(wall_lines[w], if before[w] then "line" else "dim") end
    add(edges, "line"); add(foot_lines, "line"); add(back_edges, "dim"); add(posts, "dim")
    for l = 0, b.n do
        add(slab_frames[l], if above and l == b.n then "line" else "dim")
        add(slab_lines[l], if above and l == b.n then "line" else "dim")
    end
    add(edges_dark, "line"); add(back_dark, "dim")
end

-- How near the first wall or floor before a place is, as a part of the way there; 1: there is none.
local function first_before(eye, p)
    local first, d = 1, p - eye
    local function plane(from, by, at, inside)
        if abs(by) < 1e-6 then return end
        local k = (at - from) / by
        if k > 0 and k < 0.995 and k < first and inside(eye + d * k) then first = k end
    end
    local L, D, H = b.length, b.depth, b.height
    local function in_ends(m) return m.y >= 0 and m.y <= D and m.z <= H and m.z > -60 end
    local function in_front(m) return m.x >= 0 and m.x <= L and m.z <= H and m.z > -60 end
    local function in_floor(m) return m.x >= 0 and m.x <= L and m.y >= 0 and m.y <= D end
    plane(eye.x, d.x, 0, in_ends); plane(eye.x, d.x, L, in_ends)
    plane(eye.y, d.y, 0, in_front); plane(eye.y, d.y, D, in_front)
    for l = 0, b.n do plane(eye.z, d.z, l * STOREY, in_floor) end
    return first
end

-- Shown over all of the building though it is in it or behind it: as if it stood before the first wall there, as much
-- smaller as it is nearer. From where the pilot is that is the same picture.
local function show_over(s, eye, places, alpha)
    local need, near = 0.999, math.huge
    for _, p in places do
        local k = first_before(eye, p)
        if k < 1 then need = min(need, 0.9 * k) end
        near = min(near, norm(p - eye))
    end
    need = clamp(need, min(0.999, 0.7 / max(near, 0.7)), 0.999)
    local o = over[s]
    if o and (o.k > need or o.k < 0.4 * need or (need == 0.999 and o.k ~= need) or o.thing.gone) then
        o.thing:remove()
        o = nil
    end
    if not o then
        o = { k = if need < 0.999 then 0.8 * need else need }
        o.thing = scene.add(s.mesh, { place = { at = b.o, facing = b.facing }, solid = false, material = if s.kind == "face" then nil else line })
        over[s] = o
    end
    o.thing.pos = drone.pos + (b.o - drone.pos) * o.k
    o.thing.size = o.k
    o.thing.alpha = alpha
    if s.wide then o.thing.values = { eye = eye * o.k, wide = V(s.wide.x * o.k, s.wide.y, s.wide.z) } end
end
local function take(s)
    if over[s] then over[s].thing:remove(); over[s] = nil end
end

local function make_lit(g)
    empty(lit_pane, colors.next); empty(lit_frame, colors.next); empty(lit_dark, colors.dark)
    local us, vs, place = opening(g)
    patch(lit_pane, us, vs, place)
    frame(lit_frame, us, vs, place)
    frame(lit_dark, us, vs, place)
end
local function around(g)
    local us, vs, place = opening(g)
    return { place(us[1], vs[1]), place(us[#us], vs[1]), place(us[1], vs[#vs]), place(us[#us], vs[#vs]), b.middle(g) }
end
-- (these are there or not as a whole, and always given at once)
local function give_whole(s)
    s.mesh:change(s.corners, s.faces, { colors = table.create(#s.corners, s.color) })
    s.drawn = "whole"
end
for _, s in { lit_pane, lit_frame, lit_dark, struck } do table.remove(shapes, table.find(shapes, s)) end

-- In every picture, after b.step().
function look.step()
    local t, state = time.now, wave.state()
    -- While it waits: a small sign where the building will be, or an arrow to it.
    if b.up and state == "waiting" and not field.far then
        local c = wave.middle()
        if not mark then mark = scene.add(diamond, { place = { at = c }, target = true, solid = false, tint = hud.colors.next }) end
        mark.pos = c
        mark.look_at(mark, drone.pos)
        mark.size = (17 + 2 * math.sin(t * 3)) * PX * norm(c - drone.pos)
    elseif mark then
        mark:remove()
        mark = nil
    end
    if not b.up then return end

    local new = theme() or made ~= b.made
    local eye = b.own(drone.pos)
    local now = { eye.y < 0, eye.y > b.depth, eye.x < 0, eye.x > b.length }
    local over_it = eye.z > b.height
    local turned = over_it ~= above
    for w = 1, 4 do turned = turned or now[w] ~= before[w] end
    before, above = now, over_it
    if new then
        made, order, stood, stood_at, lit_id = b.made, "", b.stands, t, nil
        make()
    elseif #jobs > 0 then
        table.remove(jobs)()
    elseif turned or (stood ~= b.stands and t - stood_at > 0.1) then
        stood, stood_at = b.stands, t
        make_outside()
        for _, s in { edges, edges_dark, back_edges, back_dark, foot, foot_low, foot_lines } do give(s) end   -- (at once: all of it stands)
    end
    if #jobs == 0 then give_some() end
    if state == "waiting" or #jobs > 0 then return end

    put_up(eye)
    -- How far out of it the pilot is.
    local off = norm(V(max(0, -eye.x, eye.x - b.length), max(0, -eye.y, eye.y - b.depth), max(0, -eye.z, eye.z - b.height)))
    local inn = max(0, 1 - off / EASE)
    local much = {
        near = NEAR_WALL + (IN_WALL - NEAR_WALL) * inn, back = BACK_WALL + (IN_WALL - BACK_WALL) * inn,
        floor = FLOOR_OUT + (FLOOR_IN - FLOOR_OUT) * inn, line = 1, dim = 0.5 + 0.5 * inn,
    }
    for _, u in up do
        u.thing.pos = b.o
        u.thing.alpha = u.shape.much * much[u.role]
        if u.shape.wide then u.thing.values = { eye = eye, wide = u.shape.wide } end
    end

    -- The lit gap, bright over all of it, with a pane of light in it.
    local g = b.lit
    if g then
        if g.id ~= lit_id then
            lit_id = g.id
            make_lit(g)
            for _, s in { lit_pane, lit_frame, lit_dark } do give_whole(s) end
        end
        local places, m = around(g), b.world(b.middle(g))
        local beat = (0.8 + 0.2 * math.sin(t * 6)) * wave.seen(m)
        show_over(lit_frame, eye, places, beat)
        show_over(lit_pane, eye, places, 0.2 * beat)
        show_over(lit_dark, eye, places, 0.7 * wave.seen(m))
    else
        for _, s in { lit_pane, lit_frame, lit_dark } do take(s) end
    end
    -- What the map shows: the building while it comes up; then the lit gap, with an arrow to it.
    local to = if field.far then "" elseif state ~= "done" then "dot" elseif g then "gap" else ""
    if goal and goal.data.to ~= to then goal:remove(); goal = nil end
    if to ~= "" then
        local at = b.world(if to == "gap" then b.middle(g) else V(b.length / 2, b.depth / 2, b.height / 2))
        if not goal then
            goal = scene.add(diamond, { place = { at = at }, size = 0.1, alpha = 0, target = if to == "dot" then "dot" else true, solid = false })
            goal.data.to = to
        end
        goal.pos = at
    end

    -- What was run into, in amber for a moment.
    if hit then
        empty(struck, colors.warn)
        local places
        if hit.face == SLAB then
            slab_bay(struck, hit.level, hit.i, hit.j)
            places = { b.middle(hit) }
        elseif hit.level < 0 then
            foot_bay(struck, hit.face, hit.i, false)
            places = { b.on(hit.face, (hit.i + 0.5) * BAY, -1) }
        else
            wall_bay(struck, hit.face, hit.level, hit.i)
            places = { b.middle(hit) }
        end
        give_whole(struck)
        struck.places, hit = places, nil
    end
    local still = 1 - (t - hit_at) / 0.7
    if still > 0 then show_over(struck, eye, struck.places, 0.75 * still) else take(struck) end
end

return look
