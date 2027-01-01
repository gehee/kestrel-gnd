-- An island of rock that floats: columns side by side, a lowest point under them, and tunnels bored through it. Here is
-- its shape and nothing of the game. It is made with its top in the middle at (0, 0, 0) and put where it hangs at the end.
-- r:work() does a part of it each time. Axes as in util.luau: x north, y east, z down.
local u = require("util")
local V = vector.create
local dot, cross, norm = vector.dot, vector.cross, vector.magnitude
local floor, ceil, sin, cos, sqrt, abs, max, min, huge, pi = math.floor, math.ceil, math.sin, math.cos, math.sqrt, math.abs, math.max, math.min, math.huge, math.pi
local clamp, unit, lerp, along, near_segment, round, hypot, clip = u.clamp, u.unit, u.lerp, u.along, u.near_segment, u.round, u.hypot, u.clip
local UP = u.UP
local DEG = pi / 180

local rock = {}
rock.TUNNEL, rock.SHAFT = 3.0, 3.5             -- a tunnel's clear radius, and the shaft's
rock.COLLAR, rock.REACH = 1.0, 3.0             -- the cut stone round an entrance; and no farther than this out of the rock
rock.SIZES = {                                 -- r, h, tunnels wanted, and at the least
    { 38, 28, 4, 3 }, { 30, 26, 4, 3 }, { 23, 24, 3, 3 }, { 17.5, 20, 3, 2 }, { 15, 16, 2, 2 },
}
local SIDES, FLAT = 8, cos(pi / 8)
local WALL, OVER_TOP, STEP, PIECE, BORES = 2.0, 5.0, 1.0, 3.8, 24
rock.SIDES = SIDES
local GRASS, MEADOW, EARTH, CLAY, ROCK, DEEP, PALE = u.GRASS, u.MEADOW, u.EARTH, u.CLAY, u.ROCK, u.DEEP_ROCK, u.CUT

-- What is left of flat shapes that something with flat sides is taken out of: at, out: a place on each side, and its way out.
local function take_out(shapes, at, out)
    local n, left = #at, {}
    for _, s in shapes do
        local beside = false                   -- (most are nowhere near it)
        for k = 1, n do
            beside = true
            for _, p in s do if dot(p - at[k], out[k]) < 0 then beside = false; break end end
            if beside then break end
        end
        if beside then table.insert(left, s) else
            local rest, parts = s, {}
            for k = 1, n do
                local part = clip(rest, at[k], out[k], 1)
                if #part > 0 then table.insert(parts, part) end
                rest = clip(rest, at[k], out[k], -1)
                if #rest == 0 then break end
            end
            if #rest == 0 then table.insert(left, s) else for _, p in parts do table.insert(left, p) end end
        end
    end
    return left
end

-- size: of SIZES; dice; over: metres over its top under the ceiling; half: how far it goes to each side; neon: its look
function rock.new(size, dice, over, half, neon)
    local r, h, want, least = table.unpack(rock.SIZES[size])
    local g = { r = r, h = h, half = half, tunnels = {}, props = {}, edges = {}, ready = false }
    local tunnels = g.tunnels
    local vert, tri, columns = {}, {}, 0

    -- ---- its shape: columns broken off each at a depth of its own

    local cell, side_n, reach = {}, 0, 0       -- the faces over and under each square of the ground, to ask quickly
    local CELL = 3
    local function bound()
        reach = 0
        for _, v in vert do reach = max(reach, abs(v.x), abs(v.y)) end
        reach += 0.01
        side_n = ceil(2 * reach / CELL)
        cell = {}
        for i, t in tri do
            local a, b, c = vert[t[1]], vert[t[2]], vert[t[3]]
            t.a, t.b, t.c = a, b, c
            local n = t.normal
            if abs(n.z) > 1e-9 then
                t.gx, t.gy = n.x / n.z, n.y / n.z
                t.z0 = a.z + a.x * t.gx + a.y * t.gy
                for x = floor((min(a.x, b.x, c.x) + reach) / CELL), floor((max(a.x, b.x, c.x) + reach) / CELL) do
                    for y = floor((min(a.y, b.y, c.y) + reach) / CELL), floor((max(a.y, b.y, c.y) + reach) / CELL) do
                        local at = x * side_n + y
                        local list = cell[at]
                        if list then table.insert(list, t) else cell[at] = { t } end
                    end
                end
            end
        end
    end
    local function over_it(t, x, y)
        local a, b, c = t.a, t.b, t.c
        local into = false
        if (a.y > y) ~= (b.y > y) and x < a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y) then into = not into end
        if (b.y > y) ~= (c.y > y) and x < b.x + (c.x - b.x) * (y - b.y) / (c.y - b.y) then into = not into end
        if (c.y > y) ~= (a.y > y) and x < c.x + (a.x - c.x) * (y - c.y) / (a.y - c.y) then into = not into end
        return into
    end
    -- So many of its faces over p: an odd number, and p is in it.
    local function within(p)
        local x, y, z = p.x, p.y, p.z
        if x <= -reach or x >= reach or y <= -reach or y >= reach then return false end
        local list = cell[floor((x + reach) / CELL) * side_n + floor((y + reach) / CELL)]
        local inside = false
        if list then
            for _, t in list do
                if t.z0 - x * t.gx - y * t.gy < z and over_it(t, x, y) then inside = not inside end
            end
        end
        return inside
    end
    local function top_at(x, y)
        if x <= -reach or x >= reach or y <= -reach or y >= reach then return nil end
        local list = cell[floor((x + reach) / CELL) * side_n + floor((y + reach) / CELL)]
        if list then
            for _, t in list do
                if -t.normal.z >= 0.5 and over_it(t, x, y) then return t.z0 - x * t.gx - y * t.gy end
            end
        end
        return nil
    end

    local function shape()
        local n = clamp(round(r / 2.4), 9, 16)
        columns = n
        local f2, f3, turn = dice:within(0, 2 * pi), dice:within(0, 2 * pi), dice:within(0, 2 * pi)
        local function spot(a, q, down)
            local o = r * (1 + 0.08 * cos(2 * a + f2) + 0.06 * cos(3 * a + f3)) * q
            return V(cos(a) * o, sin(a) * o, h * down)
        end
        local at, deep = {}, {}
        for i = 0, n - 1 do
            at[i] = turn + 2 * pi * (i + dice:within(-0.2, 0.2)) / n
            deep[i] = dice:within(0.62, 0.86)
        end
        at[n] = at[0] + 2 * pi
        local hang = along(dice:within(0, 2 * pi)) * (r * dice:within(0.1, 0.3))
        -- The top's ring, its edge, the columns' feet, two rings underneath; the top's middle and the lowest point.
        local edge, foot, under, last, hub = n, 4 * n, 7 * n, 8 * n, 9 * n
        local v = {}
        for i = 0, n - 1 do
            local w, out, lean, high = at[i + 1] - at[i], dice:within(0.96, 1.05), dice:within(0.90, 0.99), dice:within(0.025, 0.075)
            local cleft = min(deep[i], deep[(i + n - 1) % n]) - dice:within(0.03, 0.08)
            local a = { at[i], at[i] + w * dice:within(0.12, 0.26), at[i] + w * dice:within(0.72, 0.88) }
            for k = 0, 2 do
                local q = if k > 0 then out + dice:within(-0.015, 0.015) else dice:within(0.89, 0.93)
                v[edge + 3 * i + k] = spot(a[k + 1], q, if k > 0 then high + dice:within(-0.012, 0.012) else 0.085)
                v[foot + 3 * i + k] = spot(a[k + 1], if k > 0 then out * lean else q * 0.95, if k > 0 then deep[i] + dice:within(-0.02, 0.02) else cleft)
            end
            v[i] = spot(at[i], dice:within(0.58, 0.72), dice:within(0, 0.045))
            v[under + i] = spot(at[i], dice:within(0.56, 0.72), dice:within(0.78, 0.93)) + hang * 0.2
            v[last + i] = spot(at[i], dice:within(0.2, 0.34), dice:within(0.86, 0.97)) + hang * 0.6
        end
        v[hub] = V(0, 0, h * dice:within(0, 0.03))
        v[hub + 1] = V(hang.x, hang.y, h)
        local wide, high = 0, 1e9
        for i = 0, hub + 1 do
            v[i] = V(v[i].x, v[i].y, min(v[i].z, h))
            wide, high = max(wide, hypot(v[i].x, v[i].y)), min(high, v[i].z)
        end
        local k = r / wide                     -- no wider than asked for; the highest of it is its top
        vert = {}
        for i = 0, hub + 1 do
            local down = if i < foot then high else 0
            vert[i + 1] = V(v[i].x * k, v[i].y * k, if i == hub then max(0, v[i].z - high) else v[i].z - down)
        end
        tri = {}
        local sense, heart = 0, V(0, 0, h * 0.3)
        local function add(a, b, c)
            local p, q, s = vert[a + 1], vert[b + 1], vert[c + 1]
            local t = { a + 1, b + 1, c + 1, normal = unit(cross(q - p, s - p)), mid = (p + q + s) / 3 }
            sense += dot(t.normal, t.mid - heart)
            table.insert(tri, t)
        end
        for i = 0, n - 1 do
            local m = (i + 1) % n
            local e = { [0] = edge + 3 * i, edge + 3 * i + 1, edge + 3 * i + 2, edge + 3 * m }
            local f = { [0] = foot + 3 * i, foot + 3 * i + 1, foot + 3 * i + 2, foot + 3 * m }
            add(hub, m, i)
            add(i, e[1], e[0]); add(i, e[2], e[1]); add(i, m, e[2]); add(m, e[3], e[2])
            for q = 0, 2 do add(e[q], e[q + 1], f[q + 1]); add(e[q], f[q + 1], f[q]) end
            add(f[0], f[1], under + i); add(f[1], f[2], under + i); add(f[2], under + m, under + i); add(f[2], f[3], under + m)
            add(under + i, under + m, last + m); add(under + i, last + m, last + i)
            add(last + i, last + m, hub + 1)
        end
        if sense < 0 then for _, t in tri do t.normal *= -1; t[2], t[3] = t[3], t[2] end end
        bound()
    end

    -- ---- tunnels

    local function mouth(t, e) return if e == 1 then t.at[1] else t.at[#t.at] end
    local function ring(t, e) return if e == 1 then t.wall[1] else t.wall[#t.wall] end
    g.mouth, g.ring = mouth, ring

    -- One more, somewhere through it: where the stone round it is whole but at its two ends, clear of the others, and with
    -- nothing before its mouths. False: not this one.
    local function bore(kind)
        local shaft = kind == "shaft"
        if shaft and over < OVER_TOP then return false end
        local wide = if shaft then rock.SHAFT else rock.TUNNEL
        local p, d, n, from = {}, {}, 0, 0
        local flat = nil                       -- across it, level: the shaft's is the same all along
        local function apart(a, b, step)
            for _, t in tunnels do
                local gap = wide + t.r + WALL + 2 * t.r * (1 / FLAT - 1)
                for i = max(1, a), min(n, b), step do
                    for k = 1, #t.at - 1 do if near_segment(t.at[k], t.at[k + 1], p[i]) < gap then return false end end
                    for e = 1, 2 do if near_segment(mouth(t, e), mouth(t, e) + t.out[e] * 7, p[i]) < gap then return false end end
                end
            end
            return true
        end
        local room = false
        for _ = 1, 40 do
            if shaft then
                local a, bend, straight = dice:within(0, 2 * pi), dice:within(7.5, 9), dice:within(3, 5)
                local way = along(a)
                local side = V(-way.y, way.x, 0)
                flat = side
                local at = way * (dice:within(-0.2, 0.55) * r) + side * (dice:within(-0.4, 0.4) * r)
                at = V(at.x, at.y, -12)
                n = 80
                for i = 1, n do                -- down, round, and out a little under level
                    local k = clamp(((i - 1) * STEP - 12 - straight) / bend, 0, pi / 2 * 0.96)
                    d[i] = way * sin(k) - UP * cos(k)
                    p[i] = at
                    at += d[i] * STEP
                end
                from = 13 + floor(straight)
            else
                local a = dice:within(0, 2 * pi)
                local bend = if kind == "curved" then dice:within(45, 75) * DEG * (if dice:next() % 2 == 1 then 1 else -1) else 0
                local turn = dice:within(11, 11 + 0.4 * r)
                if #tunnels > 0 and dice:unit() < 0.7 then      -- beside another, rather than across its way
                    local t = tunnels[dice:next() % #tunnels + 1]
                    local w = mouth(t, 2) - mouth(t, 1)
                    a = math.atan2(w.y, w.x) + dice:within(-0.4, 0.4)
                end
                local slope = (if kind == "sloping" then dice:within(14, 24) else dice:within(0, 5)) * DEG * (if dice:next() % 2 == 1 then 1 else -1)
                local way = along(a)
                local at = V(-way.y, way.x, 0) * (dice:within(-0.62, 0.62) * r) + way * (dice:within(-0.1, 0.1) * r)
                at = V(at.x, at.y, dice:within(5, max(5.5, 0.45 * h)))
                n, from = 128, 65
                local bow = abs(bend) * turn / 2
                local function dir(s)
                    local w = along(a + bend * (if bow > 0 then clamp(s / bow, -1, 1) else 0) / 2) * cos(slope)
                    return V(w.x, w.y, -sin(slope))
                end
                p[from], d[from] = at, dir(0)
                for i = from + 1, n do p[i] = p[i - 1] + dir((i - 0.5 - from) * STEP) * STEP; d[i] = dir((i - from) * STEP) end
                for i = from - 1, 1, -1 do p[i] = p[i + 1] - dir((i + 0.5 - from) * STEP) * STEP; d[i] = dir((i - from) * STEP) end
            end
            if apart(from - 6, from + 6, 3) then room = true; break end
        end
        if not room then return false end
        local function corner(i, k, q)
            local x = if shaft then flat else unit(cross(d[i], UP))
            local a = (k - 0.5) * 2 * pi / SIDES
            return p[i] + x * (cos(a) * q) + cross(x, d[i]) * (sin(a) * q)
        end
        local function round_it(i, q)
            local inside = 0
            for k = 1, SIDES do if within(corner(i, k, q)) then inside += 1 end end
            return inside
        end
        local thick, collar = wide / FLAT + 1.1, wide / FLAT + rock.COLLAR
        if round_it(from, thick) < SIDES then return false end
        local whole, ends = {}, {}
        for e = 1, 2 do
            local go = if e == 2 then 1 else -1
            local i = from
            while i + go >= 1 and i + go <= n and round_it(i + go, thick) == SIDES do i += go end
            whole[e] = i
            local far = i
            while far >= 1 and far <= n and (round_it(far, collar) > 0 or within(p[far])) do far += go end
            if far < 2 or far >= n or abs(far - i) > 6 then return false end        -- too long a way through its side
            if dot(d[far], d[i]) < cos(2 * DEG) then return false end               -- straight there
            ends[e] = far
            local k = far
            while k >= 1 and k <= n and abs(k - far) <= 12 do                       -- and nothing before its mouth
                if within(p[k]) or round_it(k, wide) > 0 then return false end
                k += 2 * go
            end
            for c = 1, SIDES do
                local q = corner(far, c, collar)
                if hypot(q.x, q.y) > r + rock.REACH or q.z > h or q.z < -clamp(over, 0, OVER_TOP - 0.5) then return false end
            end
        end
        if ends[2] - ends[1] < 12 or not apart(ends[1] - 6, ends[2] + 6, 1) then return false end
        local t = { kind = kind, r = wide, at = {}, wall = {}, out = {}, rim = {}, foot = {}, inner = {}, face = {} }
        local steps = ends[2] - ends[1]
        local many = clamp(round(steps * STEP / PIECE) + 1, 4, 28)
        for i = 1, many do
            local at = ends[1] + steps * (i - 1) / (many - 1)
            local a = min(n - 1, floor(at))
            t.at[i] = lerp(p[a], p[a + 1], at - a)
            local way = unit(lerp(d[a], d[a + 1], at - a))
            local x = if shaft then flat else unit(cross(way, UP))
            local y = cross(x, way)
            t.wall[i] = {}
            for k = 1, SIDES do                -- hewn: no nearer than its clear radius, but not even
                local an, q = (k - 0.5) * 2 * pi / SIDES, wide / FLAT * (if i == 1 or i == many then 1 else dice:within(1, 1.1))
                t.wall[i][k] = t.at[i] + x * (cos(an) * q) + y * (sin(an) * q)
            end
        end
        for e = 1, 2 do
            local out = d[ends[e]] * (if e == 2 then 1 else -1)
            t.out[e], t.inner[e] = out, p[whole[e]]
            t.face[e] = if hypot(out.x, out.y) > 0.1 then out else V(flat.y, -flat.x, 0)
            t.rim[e], t.foot[e] = {}, {}
            local deep = abs(ends[e] - whole[e]) * STEP + 0.5
            local m = mouth(t, e)
            for k = 1, SIDES do
                local rim = corner(ends[e], k, collar)
                t.rim[e][k] = rim
                -- Wider towards the rock, as if it had been left standing when the rest was hewn away: back to where it is in it.
                local back = unit(unit(rim - m) * 0.3 - out)
                local s = 0
                while s < deep * 1.2 and not within(rim + back * s) do s += 0.4 end
                t.foot[e][k] = rim + back * min(s + 0.6, deep + 0.4)
            end
        end
        table.insert(tunnels, t)
        return true
    end

    -- Round a mouth's collar, and behind it.
    local function mouth_sides(t, e)
        local at, out, m = {}, {}, mouth(t, e)
        for k = 1, SIDES do
            at[k] = t.rim[e][k]
            out[k] = unit(cross(t.rim[e][k % SIDES + 1] - t.rim[e][k], t.out[e]))
            if dot(at[k] - m, out[k]) < 0 then out[k] *= -1 end
        end
        at[SIDES + 1], out[SIDES + 1] = t.inner[e], t.out[e] * -1
        return { at = at, out = out, m = m, r = t.r + 9 }
    end
    -- Between a ring of corners round m, from one end to the other along the way it goes.
    local function piece_sides(corners, m, on, from, to)
        local at, out = {}, {}
        for k = 1, SIDES do
            at[k] = m + (corners[k] - m) * 1.1                -- (as far out as its walls go)
            out[k] = unit(cross(corners[k % SIDES + 1] - corners[k], on))
            if dot(at[k] - m, out[k]) < 0 then out[k] *= -1 end
        end
        at[SIDES + 1], out[SIDES + 1] = m + on * to, on
        at[SIDES + 2], out[SIDES + 2] = m + on * from, on * -1
        return { at = at, out = out, m = m + on * ((from + to) / 2), r = (to - from) / 2 + 5 }
    end
    local holes = {}
    local function find_holes()
        for _, t in tunnels do
            for e = 1, 2 do
                table.insert(holes, mouth_sides(t, e))
                local m = mouth(t, e)
                table.insert(holes, piece_sides(ring(t, e), m, t.out[e], -max(0, dot(m - t.inner[e], t.out[e])) - 1, 0))
            end
            for i = 1, #t.at - 1 do
                local on = t.at[i + 1] - t.at[i]
                table.insert(holes, piece_sides(t.wall[i], t.at[i], unit(on), 0, norm(on)))
            end
        end
    end
    local function open(s)                     -- what the tunnels leave of a flat shape
        local mid, far = V(0, 0, 0), 0
        for _, p in s do mid += p end
        mid /= #s
        for _, p in s do far = max(far, norm(p - mid)) end
        local left = { s }
        for _, o in holes do
            if norm(o.m - mid) < o.r + far then left = take_out(left, o.at, o.out) end
        end
        return left
    end

    -- ---- its faces and their colours, as skin.luau wants them: skin:add(...)

    local out_skin, hang_at = nil, V(0, 0, 0)
    local function put(s, n, colour, tones)    -- one flat piece, seen from where n points to
        local c = {}
        local mid = V(0, 0, 0)
        for i, p in s do mid += p; c[i] = if tones then vector.min(colour * tones[i], V(1, 1, 1)) else colour end
        mid /= #s
        local v = {}
        for i, p in s do                       -- (a little over its edges: no pinholes between it and a finer neighbour)
            local d = p - mid
            v[i] = p + d * (0.008 / max(0.3, norm(d))) + hang_at
        end
        local flip = dot(cross(v[2] - v[1], v[3] - v[1]), n) < 0
        for i = 3, #v do
            if flip then out_skin:add(v[1], v[i], v[i - 1], c[1], c[i], c[i - 1]) else out_skin:add(v[1], v[i - 1], v[i], c[1], c[i - 1], c[i]) end
        end
    end

    -- Where an edge is halved: a little off its middle, the same for both faces that have it.
    local function halfway(a, b)
        local s = a + b
        local x = sin(s.x * 12.9898 + s.y * 78.233 + s.z * 37.719) * 437.5453
        local k = 0.5 + 0.26 * (x - floor(x) - 0.5)
        local first = a.x < b.x or (a.x == b.x and (a.y < b.y or (a.y == b.y and a.z < b.z)))
        return if first then lerp(a, b, k) else lerp(b, a, k)
    end

    local hem = {}
    local function hang_grass()                -- how far under the grass's hem each corner is, m
        local n, hang = columns, {}
        for k = 0, 3 * n - 1 do hang[k] = if k % 3 ~= 0 then dice:within(0.6, 2.6) else dice:within(2.2, 4.6) end
        for i = 0, #vert - 1 do
            hem[i + 1] = if i < n or i == 9 * n then -50 elseif i < 4 * n then -hang[i - n] elseif i < 7 * n then vert[i + 1].z - vert[i + 1 - 3 * n].z - hang[i - 4 * n] else 60
        end
    end
    local BAND = 1.9                           -- of earth under the grass
    local function dress_face(t)
        local n = columns
        local a, b, c = t.a, t.b, t.c
        local top = -t.normal.z > 0.5
        local side = not top and t[1] <= 7 * n and t[2] <= 7 * n and t[3] <= 7 * n
        local most = if top then clamp(half * 0.12, 2.8, 4.4) else 4.8
        -- The hem as a slope along the face.
        local x = unit(b - a)
        local y = cross(t.normal, x)
        local bx, cx, cy, ha = dot(b - a, x), dot(c - a, x), dot(c - a, y), hem[t[1]]
        local hb, hc = hem[t[2]] - ha, hem[t[3]] - ha
        local gx = if bx > 1e-9 then hb / bx else 0
        local gy = if abs(cy) > 1e-9 then (hc - gx * cx) / cy else 0
        local g2 = gx * gx + gy * gy
        local slope = x * gx + y * gy
        local todo = { { a, b, c } }
        while #todo > 0 do
            local l = table.remove(todo)
            local p, q, s = l[1], l[2], l[3]
            local pq, qs, sp = norm(q - p), norm(s - q), norm(p - s)
            if max(pq, qs, sp) > most then     -- its longest side first
                if pq >= qs and pq >= sp then
                    local m = halfway(p, q)
                    table.insert(todo, { p, m, s }); table.insert(todo, { m, q, s })
                elseif qs >= sp then
                    local m = halfway(q, s)
                    table.insert(todo, { q, m, p }); table.insert(todo, { m, s, p })
                else
                    local m = halfway(s, p)
                    table.insert(todo, { s, m, q }); table.insert(todo, { m, p, q })
                end
                continue
            end
            -- As if it leaned a little its own way: cut by hand, though the rock under it is flat.
            local by = if top then 0.12 else 0.36
            local lx, ly = dice:within(-by, by), dice:within(-by, by)
            local lean = unit(t.normal + V(lx, ly, dice:within(-by, by)))
            local mid = (p + q + s) / 3
            local deep = clamp(mid.z / h, 0, 1)
            local meadow = clamp(0.5 + 0.34 * sin(mid.x * 0.16 + 1) * cos(mid.y * 0.13) + 0.26 * sin(mid.x * 0.47 + mid.y * 0.22) * cos(mid.y * 0.51), 0, 1)
            local tone = { lerp(GRASS, MEADOW, if side then 0.1 else meadow), lerp(CLAY, EARTH, dice:unit()), lerp(ROCK, DEEP, min(1, deep * 1.15)) }
            -- Beds in the rock, a little warmer and paler by turns, that dip as they go round.
            local bed = sin(mid.z * 1.15 + 1.6 * sin(mid.x * 0.10) + 1.4 * sin(mid.y * 0.12))
            for part = 1, 3 do
                local kept = { p, q, s }
                if not side then
                    if part ~= (if top then 1 else 3) then continue end
                elseif g2 > 1e-9 then
                    local h0, h1 = a + slope * (-ha / g2), a + slope * ((BAND - ha) / g2)
                    if part > 1 then kept = clip(kept, if part == 2 then h0 else h1, slope, 1) end
                    if part < 3 and #kept > 0 then kept = clip(kept, if part == 1 then h0 else h1, slope, -1) end
                elseif part ~= 3 then continue end
                if #kept < 3 then continue end
                local colour = u.shade(u.vary(if part == 3 then lerp(tone[3], if bed > 0 then PALE else CLAY, 0.20 * abs(bed)) else tone[part], dice, if part == 3 then 0.07 else 0.05), lean)
                for _, z in open(kept) do
                    -- The light goes on from one to the next: worn hollows, and shade under the turf that hangs over.
                    local tones = {}
                    for m, o in z do
                        local worn = sin(o.x * 0.43 + o.z * 0.31 + 0.7) * cos(o.y * 0.39 - o.z * 0.27)
                        local under = if side then ha + dot(o - a, slope) else 9
                        tones[m] = if part == 1 then (if top then 1 + 0.10 * worn else 1.08 - 0.16 * clamp(1 + under / 2.5, 0, 1))
                            elseif part == 2 then 0.70 + 0.34 * clamp(under / BAND, 0, 1)
                            else (1 + 0.15 * worn) * (if side then 0.80 + 0.20 * clamp((under - BAND) / 3.5, 0, 1) else 1)
                    end
                    put(z, t.normal, colour, tones)
                end
            end
        end
    end

    -- Dark stone, for the look of lines of light.
    local LIGHT = unit(V(-0.35, 0.5, -0.8))
    local function stone(light, warm)
        local dark, pale = lerp(V(0.014, 0.016, 0.02), u.DARK, 0.25), lerp(V(0.62, 0.64, 0.66), u.OTHER, 0.5)
        return lerp(dark, lerp(pale, V(0.70, 0.58, 0.38), warm), clamp(light, 0, 1) * 0.72)
    end
    local function neon_face(t)
        local light = clamp(0.34 + 0.6 * dot(t.normal, LIGHT) + dice:within(-0.07, 0.07), 0.03, 0.9)
        local c = stone(light, clamp((-t.normal.z - 0.5) * 1.6, 0, 0.7))
        for _, z in open({ t.a, t.b, t.c }) do put(z, t.normal, c) end
    end
    local function find_edges()                -- where two faces meet, without what the mouths took of them
        local known = {}
        for _, t in tri do
            for i = 1, 3 do
                local p, q = t[i], t[i % 3 + 1]
                local key = min(p, q) * 1000 + max(p, q)
                local o = known[key]
                if not o then known[key] = t else
                    local left = { { 0, 1 } }
                    local a, d = vert[min(p, q)], vert[max(p, q)] - vert[min(p, q)]
                    for _, s in holes do
                        local lo, hi = 0, 1
                        for k = 1, #s.at do
                            local f, e = dot(a - s.at[k], s.out[k]), dot(d, s.out[k])
                            if abs(e) < 1e-9 then if f > 0 then hi = -1 end elseif e > 0 then hi = min(hi, -f / e) else lo = max(lo, -f / e) end
                        end
                        if hi > lo then
                            local still = {}
                            for _, z in left do
                                if lo > z[1] then table.insert(still, { z[1], min(lo, z[2]) }) end
                                if hi < z[2] then table.insert(still, { max(hi, z[1]), z[2] }) end
                            end
                            left = still
                        end
                    end
                    for _, z in left do
                        if z[2] - z[1] > 1e-3 then
                            table.insert(g.edges, { a = a + d * z[1] + hang_at, b = a + d * z[2] + hang_at, n1 = o.normal, n2 = t.normal })
                        end
                    end
                end
            end
        end
    end

    -- A tunnel's walls, lit from both its ends, and the cut stone round its mouths.
    local function cave(n, day, cut)
        local up = -n.z
        local c = lerp(lerp(DEEP, ROCK, 0.35), CLAY, clamp(up * 1.3 - 0.2, 0, 0.8))
        return lerp(V(0.05, 0.05, 0.09), c, clamp((0.62 + 0.2 * up + 1.3 * cut) * (0.35 + 0.65 * day), 0, 1))
    end
    local function line_tunnel(t)
        for i = 1, #t.at - 1 do
            local mid = (t.at[i] + t.at[i + 1]) / 2
            local day = 0.34 + 0.66 * math.exp(-min(norm(mid - mouth(t, 1)), norm(mid - mouth(t, 2))) / 7)
            for k = 1, SIDES do
                local m = k % SIDES + 1
                local q = { t.wall[i][k], t.wall[i][m], t.wall[i + 1][m], t.wall[i + 1][k] }
                for part = 0, 1 do
                    local s = { q[1], q[part + 2], q[part + 3] }
                    local n = unit(cross(s[2] - s[1], s[3] - s[1]))
                    if dot(mid - s[1], n) < 0 then n *= -1 end
                    local cut = 0.07 * (((k - 1) * 5 + (i - 1) * 3 + part) % 4 - 1.5)
                    if neon then put(s, n, stone((0.4 - 0.32 * n.z + cut) * day, 0)) else
                        local tones = {}
                        for c, o in s do
                            local w = o - mouth(t, 1)
                            tones[c] = 1 + 0.17 * sin(w.x * 1.1 + w.z * 0.7) * cos(w.y * 1.3 - w.z * 0.5)
                        end
                        put(s, n, cave(n, day, cut), tones)
                    end
                end
            end
        end
        for e = 1, 2 do
            for k = 1, SIDES do
                local m = k % SIDES + 1
                local q = { t.rim[e][k], t.rim[e][m], t.foot[e][m], t.foot[e][k] }
                local n = unit((q[1] + q[2]) / 2 - mouth(t, e))
                put(q, n, if neon then stone(0.34 - 0.4 * n.z + 0.05 * ((k - 1) % 3 - 1), 0) else u.shade(PALE, n))
            end
        end
    end

    -- ---- what is on its top: a stream that falls over its edge, a hamlet, groves, tufts and flowers

    local function off_mouths(p)               -- so far from the collar of the nearest
        local near = 1e9
        for _, t in tunnels do
            for e = 1, 2 do
                local m, o = mouth(t, e), t.out[e]
                if -o.z >= 0.5 or m.z <= 9 then -- (else far under its edge)
                    local q = V(m.x, m.y, p.z)
                    near = min(near, near_segment(q, q + V(o.x, o.y, 0) * 8, p) - t.r - rock.COLLAR)
                end
            end
        end
        return near
    end
    local function off_shaft(p)
        local near = 1e9
        for _, t in tunnels do
            for e = 1, 2 do if -t.out[e].z > 0.5 then near = min(near, hypot(p.x - mouth(t, e).x, p.y - mouth(t, e).y)) end end
        end
        return near
    end
    local function stands(x, y, wide)          -- room for something so wide there, its whole foot on it: the place
        local low = -1e9
        for i = 0, 6 do
            local o = if i > 0 then along(i * pi / 3) * wide else V(0, 0, 0)
            local z = top_at(x + o.x, y + o.y)
            if not z then return nil end
            low = max(low, z)
        end
        local at = V(x, y, low)
        return if off_mouths(at) > 3.5 + wide then at else nil
    end
    local LIFT = 0.05
    local function patch(a, b, c, d, colour)   -- lies on the grass, in pieces that follow it
        local n = clamp(ceil(max(norm(b - a), norm(c - b), norm(d - c), norm(a - d)) / 1.8), 1, 5)
        local function at(i, k)
            local v = lerp(lerp(a, b, i / n), lerp(d, c, i / n), k / n)
            return V(v.x, v.y, (top_at(v.x, v.y) or v.z) - LIFT)
        end
        for i = 0, n - 1 do for k = 0, n - 1 do put({ at(i, k), at(i + 1, k), at(i + 1, k + 1), at(i, k + 1) }, UP, colour) end end
    end
    local way, wide, steps = {}, clamp(r * 0.038, 0.7, 1.35), 0
    local function stream()
        local best, column, n = 0, nil, columns
        for i = 0, n - 1 do                    -- to the middle of a column's edge with no mouth under it, and down that
            local a, b = (vert[n + 3 * i + 2] + vert[n + 3 * i + 3]) / 2, (vert[4 * n + 3 * i + 2] + vert[4 * n + 3 * i + 3]) / 2
            local near = 1e9
            for _, t in tunnels do for e = 1, 2 do near = min(near, near_segment(a, b, mouth(t, e)) - t.r - rock.COLLAR) end end
            near = min(near, off_mouths(a * 0.7)) + dice:unit()
            if near > best then best, column = near, i end
        end
        if not column or best <= wide + 2.5 then return end
        local a, b, c, d = vert[n + 3 * column + 2], vert[n + 3 * column + 3], vert[4 * n + 3 * column + 2], vert[4 * n + 3 * column + 3]
        local m, side, foot = (a + b) / 2, unit(b - a), (c + d) / 2
        local out, len, bow = math.atan2(m.y, m.x), hypot(m.x, m.y), if dice:within(-1, 1) > 0 then 1 else -1
        for i = 0, 8 do
            local k = i / 8
            local p = along(out) * (len * (0.34 + 0.66 * k)) + along(out + pi / 2) * (sin(k * pi * 1.6 + 0.5) * (1 - k) * 0.10 * r * bow)
            local z = top_at(p.x, p.y)
            p = if i == 8 then m elseif z then V(p.x, p.y, z) else lerp(way[steps] or m, m, 0.5)
            if off_mouths(p) < wide + 1.5 then steps = 0; way = {} else steps += 1; way[steps] = p end      -- (it begins past a mouth)
        end
        if steps < 3 then steps = 0; way = {}; return end
        local function on(p) return V(p.x, p.y, top_at(p.x, p.y) or p.z) end
        local l0, r0 = nil, nil
        local sand = u.shade(CLAY, UP)
        for i = 1, steps do
            local across = if i == steps then side else unit(cross(unit(way[min(i + 1, steps)] - way[max(i - 1, 1)]), UP))
            local w = wide * (if i > 1 then 0.75 + 0.25 * (i - 1) / (steps - 1) else 0.3) * dice:within(0.9, 1.12)
            local l1, r1 = way[i] + across * w, way[i] - across * w
            if l0 and dot(l1 - r1, l0 - r0) < 0 then l1, r1 = r1, l1 end
            if i < steps then l1, r1 = on(l1), on(r1) end
            if l0 then
                local m0, m1, bank = lerp(l0, r0, dice:within(0.35, 0.65)), lerp(l1, r1, dice:within(0.35, 0.65)), (l1 - r1) * 0.22
                patch(l0 + bank, r0 - bank, r1 - bank, l1 + bank, u.vary(sand, dice, 0.05))
                LIFT = 0.10
                patch(l0, m0, m1, l1, u.shade(u.vary(u.WATER, dice, 0.14), UP))
                patch(m0, r0, r1, m1, u.shade(u.vary(u.WATER, dice, 0.14), UP))
                LIFT = 0.05
            end
            l0, r0 = l1, r1
        end
        local face = unit(cross(side, foot - m))
        if dot(face, m) < 0 then face *= -1 end
        local down = foot - m
        g.fall = { top = m + hang_at, down = unit(down), long = norm(down) + 4.5, out = unit(V(face.x, face.y, 0)), wide = wide }
    end
    local function off_stream(p)
        local near = 1e9
        for i = 1, steps - 1 do near = min(near, near_segment(way[i], way[i + 1], p)) end
        return near - wide
    end
    local function apart(p, w)
        for _, o in g.props do if hypot(p.x - o.x, p.y - o.y) < (o.r + w) * 0.92 then return false end end
        return off_stream(p) > w + 0.6
    end
    local function add(kind, at, w, tall)
        table.insert(g.props, { kind = kind, x = at.x, y = at.y, at = at + hang_at + V(0, 0, 0.08), r = w, h = tall, pick = dice:next() })
    end
    local function shadow(at, w, tall)         -- on the grass, away from the sun
        local to = unit(V(-u.SUN.x, -u.SUN.y, 0))
        local side, len = V(-to.y, to.x, 0), tall * 1.05
        for _ = 1, 4 do
            if top_at(at.x + to.x * len, at.y + to.y * len) then break end
            len *= 0.6
        end
        local q = { at + side * w, at + to * len, at - side * w, at - to * (w * 0.8) }
        for _, p in q do if not top_at(p.x, p.y) or off_stream(p) < 0.4 then return end end
        patch(q[1], q[2], q[3], q[4], lerp(u.shade(lerp(GRASS, MEADOW, 0.45), UP), V(0.09, 0.15, 0.17), 0.42))
    end
    local room = max(0, over - 0.4)            -- (nor over the ceiling set)
    local function fits(at, tall) return tall * 1.12 <= over + at.z end
    local function hamlet()
        local green, q = nil, -1e9
        if room > 3.2 then
            for _ = 1, 60 do
                local p = along(dice:within(0, 2 * pi)) * (r * dice:within(0.15, 0.62))
                local at = stands(p.x, p.y, 4)
                if at then
                    local w = min(off_mouths(at), 16) + min(off_stream(at), 9) + dice:unit()
                    if w > q then q, green = w, at end
                end
            end
        end
        if not green then return end
        local wide_, tall = clamp(r * 0.078, 1.7, 2.6), 0
        tall = min(wide_ * 1.75, room / 1.12)
        local many, made, first = if r > 34 then 6 elseif r > 26 then 5 elseif r > 20 then 4 else 3, 0, nil
        for _ = 1, 160 do
            if made >= many then break end
            local p = green + along(dice:within(0, 2 * pi)) * (if made > 0 then dice:within(2.6, 6.5) * wide_ else 0)
            local at = stands(p.x, p.y, wide_ * 1.25)
            if at and off_shaft(at) >= 14 and apart(at, wide_ * 1.95) and fits(at, tall) then
                add("house", at, wide_, tall * dice:within(0.94, 1))
                shadow(at, wide_ * 0.95, tall * 1.1)
                made += 1
                if not first then first = at else
                    -- A trodden path to it from the first.
                    local to = at - first
                    local side = unit(cross(to, UP))
                    local bow, l0, r0 = dice:within(-0.16, 0.16) * norm(to), nil, nil
                    for k = 0, 6 do
                        local c = first + to * (k / 6) + side * (bow * sin(k * pi / 6))
                        local l1, r1 = c + side * (0.42 * dice:within(0.8, 1.2)), c - side * (0.42 * dice:within(0.8, 1.2))
                        if not top_at(l1.x, l1.y) or not top_at(r1.x, r1.y) then break end
                        if l0 then patch(l0, r0, r1, l1, u.shade(u.vary(lerp(CLAY, MEADOW, 0.25), dice, 0.07), UP)) end
                        l0, r0 = l1, r1
                    end
                end
            end
        end
    end
    -- Pines in groves and some alone, bushes and boulders between them; near the shaft only what is low.
    local grove, planted = {}, 0
    local trees = floor(clamp(r * 1.25, 16, 46))
    local function plant(i)
        if #grove == 0 then for k = 1, 5 do grove[k] = along(dice:within(0, 2 * pi)) * (r * dice:within(0.35, 0.85)) end end
        if planted >= trees then return end
        local alone = i % 4 == 0
        local p = if alone then along(dice:within(0, 2 * pi)) * (r * sqrt(dice:within(0.02, 0.92))) else grove[i % 5 + 1] + along(dice:within(0, 2 * pi)) * (r * 0.22 * sqrt(dice:unit()))
        local kind = dice:unit()
        local tree = kind < 0.74 and room > 3
        local leafy = tree and (if alone then kind < 0.44 else i % 5 == 1 and kind < 0.5)
        local tall = if tree then (if leafy then 0.78 else 1) * min(dice:within(0.62, 1) * clamp(r * 0.24, 4.6, 8), room) else min(dice:within(0.7, 1.4), max(0.4, room))
        local w = tall * (if leafy then dice:within(0.36, 0.44) elseif tree then dice:within(0.25, 0.31) else dice:within(0.7, 1))
        local at = stands(p.x, p.y, w * 0.8)
        if not at or not apart(at, w * 0.85) or (tree and off_shaft(at) < 14) or not fits(at, tall) then return end
        add(if leafy then "leafy" elseif tree then "pine" elseif kind < 0.87 then "bush" else "boulder", at, w, tall)
        shadow(at, w * 0.7, if tree then tall else tall * 0.7)
        planted += 1
    end
    local flecks = floor(clamp(r * 7, 90, 260))
    local function fleck(i)                    -- tufts and flowers, in drifts
        local p = along(dice:within(0, 2 * pi)) * (r * sqrt(dice:unit()))
        local drift, a, tall = sin(p.x * 0.31 + 2) * cos(p.y * 0.27), dice:within(0, 2 * pi), dice:within(0.22, 0.5)
        local flower = drift > 0.35 and i % 3 ~= 0
        local z = top_at(p.x, p.y)
        if not z then return end
        local at = V(p.x, p.y, z)
        if off_mouths(at) < 1 or off_stream(at) < 0.3 or not fits(at, tall) then return end
        local side = along(a) * (if flower then 0.13 else 0.16)
        local c = if flower then (if i % 2 == 1 then V(0.95, 0.88, 0.62) else V(0.80, 0.62, 0.84)) else u.shade(u.vary(if i % 2 == 1 then MEADOW else GRASS, dice, 0.22), UP)
        local s = { at - side, at + side, at + UP * tall + along(a + 1.3) * (0.3 * tall) }
        local n = cross(s[2] - s[1], s[3] - s[1])
        put(s, n, c)
        put(s, n * -1, c * 0.86)
    end

    -- ---- one part after the other

    local bores, tries, bent = 0, 0, false
    local function try()                       -- shapes, and in each tunnel after tunnel until it has all it is to have
        if bores == 0 then
            table.clear(tunnels)
            bent = false
            shape()
        end
        local kind = if size < 4 and bores < 20 and #tunnels == 0 then "shaft" elseif bores % 4 == 0 then "sloping" elseif bores % 4 == 1 and bent then "straight" else "curved"
        if bore(kind) then bent = bent or kind == "sloping" or kind == "curved" end
        bores += 1
        if bores < BORES and #tunnels < want then return false end
        bores = 0
        -- (Asking for less the longer it takes.)
        local enough = max(if tries < 60 then least else 2, want - tries // 3)
        tries += 1
        return #tunnels >= enough and bent
    end
    local stage, part, gone = 1, 0, 0
    local function each(count, some, act)
        for _ = 1, some do
            if part >= count then break end
            part += 1
            act(part)
        end
        gone = if count > 0 then part / count else 1
        if part < count then return false end
        part = 0
        return true
    end
    local STAGES = {
        function()
            for _ = 1, 3 do if try() then find_holes(); hang_grass(); return true end end
            return false
        end,
        function() return each(#tri, 5, function(i) if neon then neon_face(tri[i]) else dress_face(tri[i]) end end) end,
        function() return each(#tunnels, 1, function(i) line_tunnel(tunnels[i]) end) end,
        function() if neon then find_edges() else stream() end return true end,
        function() if not neon then hamlet() end return true end,
        function() return neon or each(trees * 14, 24, function(i) plant(i - 1) end) end,
        function() return neon or each(flecks, 60, function(i) fleck(i - 1) end) end,
    }
    -- What a step of each takes, and all of them together (as in gorge.luau).
    local STEPS, ALL = { 2.6, 0.3, 0.3, 6, 0.7, 0.13, 0.3 }, { 40, 16, 1, 6, 0.7, 1.8, 0.9 }
    local sum = 0
    for _, t in ALL do sum += t end
    -- True: all of it is made; and what it took. skin: where its faces go; o: where it hangs, its top's middle.
    function g:work(skin, o)
        out_skin, hang_at = skin, o
        local took = STEPS[stage] or 0
        gone = if stage == 1 then min(0.9, tries / 12) else 0
        if stage <= #STAGES and STAGES[stage]() then stage += 1; gone = 0 end
        local done = if stage <= #STAGES then ALL[stage] * gone else 0
        for i = 1, stage - 1 do done += ALL[i] end
        self.gone = max(self.gone or 0, done / sum)
        if stage <= #STAGES then return false, took end
        if not self.ready then
            -- From here on where it hangs.
            for _, t in tunnels do
                for i, p in t.at do t.at[i] = p + o end
                for _, w in t.wall do for k, p in w do w[k] = p + o end end
                for e = 1, 2 do
                    for k = 1, SIDES do t.rim[e][k] += o; t.foot[e][k] += o end
                end
            end
            self.o, self.ready, self.tries = o, true, tries
        end
        return true, took
    end
    function g.within(p) return within(p - g.o) end
    -- In which of them a place is; wider: metres past its clear radius.
    function g.tunnel_at(p, wider)
        for i, t in tunnels do
            if dot(p - t.at[1], t.out[1]) <= 0 and dot(p - t.at[#t.at], t.out[2]) <= 0 then
                for k = 1, #t.at - 1 do if near_segment(t.at[k], t.at[k + 1], p) <= t.r + wider then return i end end
            end
        end
        return nil
    end
    return g
end

return rock
