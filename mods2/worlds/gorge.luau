-- A canyon of floating land with a river in it, made from a number: the same number at the same field is the same
-- canyon. Here is its shape and nothing of the game: where the river goes, what spans it, the ground in cells (each all
-- that is nearest to a point of its own), what of a cell is rock, its faces and their colours, and what grows on it.
--
-- g:work() does a small part of it each time, so that the picture goes on meanwhile, and says how much that was. Axes as in util.luau: x north,
-- y east, z down. Heights (top, roof, floor, bed ...) are over the take-off, up.
local u = require("util")
local V = vector.create
local dot, cross, norm = vector.dot, vector.cross, vector.magnitude
local floor, ceil, sin, cos, sqrt, abs, max, min, huge, pi, atan2 = math.floor, math.ceil, math.sin, math.cos, math.sqrt, math.abs, math.max, math.min, math.huge, math.pi, math.atan2
local clamp, smooth, unit, lerp, along, near_segment, round, hypot = u.clamp, u.smooth, u.unit, u.lerp, u.along, u.near_segment, u.round, u.hypot
local UP = u.UP

local gorge = {}

gorge.MOST_NUMBER = 999
gorge.CUT = 3.8                                -- a tunnel's clear width to each side
gorge.HOME_OFF = 5.0                           -- the take-off may be so far from what it was laid out round
local LOWEST, SPACE, TIGHT, BEND, WALL = 3.0, 4.6, 5.0, 9.5, 11.0
local ARCH, CAVE, CUT, CUT_HIGH, THICK = 10.0, 8.0, gorge.CUT, 7.5, 4.0
local LEAST_HIGH, MOST_HIGH, END, MOST_LONG, HOME_OFF = 19.0, 44.0, 10.0, 330.0, gorge.HOME_OFF
local STEP, KNOT, BED, ALONG_EDGE, WALKS = 3.0, 12.0, 4.5, 6.5, 44
local TOUCH, CLOSER, CLOSE = 1.0, 2.0, 3.5     -- so far into the rock all round: a hit; so near to it: close
gorge.CLOSER, gorge.CLOSE = CLOSER, CLOSE

-- The clear width of its pools, clear round the take-off, a wall at its thickest, how long it has to be.
local SIZES = {
    { wide = 16, home = 20, wall = 13, least = 170 }, { wide = 14, home = 16, wall = 10, least = 120 },
    { wide = 12, home = 13, wall = 8, least = 80 }, { wide = 10, home = 10, wall = 6, least = 52 },
}
local MASS, SPAN, TUNNEL, SPIRE = 1, 2, 3, 4   -- what is solid of a cell; nil: nothing
local TOP, ROOF, FLOOR, UNDER, BED_TOP, BED_UNDER = 1, 2, 3, 4, 5, 6
local SAND, WARM_ROCK, DIM = V(0.74, 0.62, 0.46), V(0.70, 0.53, 0.43), V(0.33, 0.29, 0.36)
local GRASS, MEADOW, EARTH, CLAY, ROCK, DEEP, PALE, WATER, FOAM = u.GRASS, u.MEADOW, u.EARTH, u.CLAY, u.ROCK, u.DEEP_ROCK, u.CUT, u.WATER, u.FOAM

-- land: { home, bounded, x0, x1, y0, y1 (what there is of the field), reach, low (field.floor), top (field.top),
-- edge(x, y): metres to the field's edge, rise(p): how much higher than the take-off the ground is there }
function gorge.new(number, land)
    local g = { number = number, land = land, home = land.home, ready = false, finds = {}, narrows = {}, props = {} }
    local dice = u.dice(number * 2654435761)   -- (under 2^53: exact)
    local hx, hy = land.home.x, land.home.y
    local x0, x1, y0, y1 = land.x0, land.x1, land.y0, land.y1
    local edge_room = land.edge
    local size = 1
    local river = 2.2                          -- half the water's width
    g.river = river

    local rise = 0
    if land.rise then
        for i = 0, 8 do
            for k = 0, 8 do
                local x, y = x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * k / 8
                if edge_room(x, y) > -5 then rise = max(rise, land.rise(x, y)) end
            end
        end
    end
    local low = land.low + LOWEST + rise + (if rise > 0 then 0.3 else 0)
    local high = min(land.top, low + MOST_HIGH)
    g.low, g.high = low, high
    g.no_height = high - low < LEAST_HIGH

    -- ---- where the river goes

    local best_q, best = -1e9, nil
    -- One way for it, drawn as it goes, from somewhere both ways until there is no more room or it is long enough.
    local function walk()
        local z = SIZES[size]
        local clear_home, pool = z.home + HOME_OFF + 9, z.wide / 2
        local function room(x, y, half)
            if x < x0 or x > x1 or y < y0 or y > y1 then return -1 end
            return min(edge_room(x, y) - half - ALONG_EDGE, hypot(x - hx, y - hy) - clear_home)
        end
        local fx, fy, any = 0, 0, false
        for _ = 1, 40 do
            fx = dice:within(x0, x1)
            fy = dice:within(y0, y1)
            if room(fx, fy, pool) >= 0 then any = true; break end
        end
        if not any then return end
        local first = dice:within(0, 2 * pi)
        local want = dice:within(0.75, 1.0) * MOST_LONG
        local xs, ys, hs = { fx }, { fy }, { pool }
        for way = 0, 1 do
            local h, bend, hold = first + (if way == 1 then pi else 0), 0, 0
            local left, half = dice:within(8, 14), pool
            local tight_here = false
            local px, py = fx, fy
            if way == 1 then
                local n = #xs
                for i = 1, n // 2 do
                    local o = n + 1 - i
                    xs[i], xs[o], ys[i], ys[o], hs[i], hs[o] = xs[o], xs[i], ys[o], ys[i], hs[o], hs[i]
                end
            end
            local n = #xs
            while (n - 1) * STEP < (if way == 1 then want else want * 0.55) do
                if left <= 0 then
                    tight_here = not tight_here
                    left = if tight_here then dice:within(48, 95) else dice:within(12, 20)
                    hold = 0
                end
                half += clamp((if tight_here then TIGHT / 2 else pool) - half, -1.6, 1.6)
                local tight = if tight_here then BEND else half + 6
                if hold <= 0 then
                    local to = if bend > 0 then -1 elseif bend < 0 then 1 elseif dice:next() % 2 == 1 then 1 else -1
                    bend = to * (if tight_here then dice:within(0.6, 1.0) else dice:within(0.2, 0.9)) / tight
                    hold = if tight_here then dice:within(9, 27) else dice:within(12, 30)
                end
                -- Of the bends there can be, the nearest to that one that leads somewhere.
                local cheapest, take = 1e9, 0
                local widest = pool + half + WALL
                for i = -3, 3 do
                    local b = i / 3 / tight
                    local least, qx, qy, a = 1e9, px, py, h
                    for k = 1, 6 do
                        a += b * STEP
                        qx += cos(a) * STEP
                        qy += sin(a) * STEP
                        least = min(least, room(qx, qy, half))
                        if k % 2 == 0 then
                            local o, to = 1, n - 12
                            while o <= to do
                                local dx, dy = xs[o] - qx, ys[o] - qy
                                local d = sqrt(dx * dx + dy * dy)
                                local apart = hs[o] + half + WALL
                                if d < apart then least = min(least, d - apart); break end
                                o += max(1, floor((d - widest) / STEP))      -- (its points are STEP apart: none before that is near)
                            end
                        end
                        if least < 0 then break end
                    end
                    local cost = abs(b - bend) * tight + (if least < 0 then 100 elseif least < 4 then 0.12 * (4 - least) else 0)
                    if cost < cheapest then cheapest, take = cost, b end
                end
                if cheapest >= 100 then break end
                h += take * STEP
                px += cos(h) * STEP
                py += sin(h) * STEP
                n += 1
                xs[n], ys[n], hs[n] = px, py, half
                hold -= STEP
                left -= STEP
            end
        end
        local n = #xs
        local len = (n - 1) * STEP
        if len < z.least then return end
        -- Long, winding, and round the pilot rather than off to one side.
        local seen, ways, turned = {}, 0, 0
        local west, east, south, north = 1e9, -1e9, 1e9, -1e9
        for i = 1, n do
            if i > 2 then
                local d = atan2(ys[i] - ys[i - 1], xs[i] - xs[i - 1]) - atan2(ys[i - 1] - ys[i - 2], xs[i - 1] - xs[i - 2])
                turned += abs(d - 2 * pi * round(d / (2 * pi)))
            end
            local s = floor(clamp((atan2(ys[i] - hy, xs[i] - hx) / pi + 1) * 6, 0, 11))
            if not seen[s] then seen[s] = true; ways += 1 end
            west, east, south, north = min(west, ys[i]), max(east, ys[i]), min(south, xs[i]), max(north, xs[i])
        end
        -- Bends side by side: places for a tunnel from one to the other.
        local necks, i = 0, 6
        while i + 5 <= n and necks < 3 do
            local ax, ay = xs[i + 1] - xs[i - 1], ys[i + 1] - ys[i - 1]
            local al = hypot(ax, ay)
            local k = i + 11
            while k + 5 <= n do
                local dx, dy = xs[k] - xs[i], ys[k] - ys[i]
                local m = sqrt(dx * dx + dy * dy)
                local walls = hs[i] + hs[k]
                if m > walls + 32 then
                    k += max(1, floor((m - 2 * pool - 32) / STEP))
                else
                    if m >= walls + 9 then
                        local bx, by = xs[k + 1] - xs[k - 1], ys[k + 1] - ys[k - 1]
                        if abs(ax * dy - ay * dx) >= 0.75 * m * al and abs(bx * dy - by * dx) >= 0.75 * m * hypot(bx, by) then
                            necks += 1
                            i += 6
                            break
                        end
                    end
                    k += 1
                end
            end
            i += 1
        end
        local q = 45 * necks + len + 13 * ways + 11 * min(turned, 24) + 0.25 * (min(east - west, 150) + min(north - south, 150)) + dice:within(0, 25)
        if q <= best_q then return end
        best_q = q
        local back = hypot(xs[n] - hx, ys[n] - hy) < hypot(xs[1] - hx, ys[1] - hy)     -- it begins nearer to the pilot
        best = { x = {}, y = {}, half = {} }
        for o = 1, n do
            local from = if back then n + 1 - o else o
            best.x[o], best.y[o], best.half[o] = xs[from], ys[from], hs[from]
        end
    end

    local wx, wy, wz, wh, ways = nil, nil, {}, nil, 0         -- along the river's middle, STEP apart
    local head, edge, drop = 0, 0, 0
    local rapid, gaps = {}, {}
    local thick, rim, shelf = { {}, {} }, { {}, {} }, { {}, {} }

    local function bed_at(s)
        -- Down from the falling water to the edge: gently, and most of it in a rapid or two.
        local k = clamp((s - head) / max(1, edge - head), 0, 1)
        local steps = if #rapid == 0 then 0 else 0.68
        local down = (1 - steps) * k
        for _, r in rapid do down += steps / #rapid * smooth((s - r + 3.5) / 7) end
        return low + BED + drop * (1 - down)
    end
    local function way_at(s)                                  -- its place, and how far to each side it is clear
        local at = clamp(s / STEP, 0, ways - 1.001)
        local i = floor(at)
        local k = at - i
        i += 1
        return V(wx[i] + (wx[i + 1] - wx[i]) * k, wy[i] + (wy[i + 1] - wy[i]) * k, wz[i] + (wz[i + 1] - wz[i]) * k), wh[i] + (wh[i + 1] - wh[i]) * k
    end
    local function half_at(s)
        local at = clamp(s / STEP, 0, ways - 1.001)
        local i = floor(at)
        return wh[i + 1] + (wh[i + 2] - wh[i + 1]) * (at - i)
    end
    -- The nearest of the way to a place, along the ground: how far along it, and how far off, to the right of it.
    -- about: roughly where on the way that is, if it is known.
    local function along_way(x, y, about)
        local nearest, s, side, reach = 1e18, 0, 1, 1e9
        local function piece(i)
            local ax, ay = wx[i], wy[i]
            local dx, dy, ex, ey = wx[i + 1] - ax, wy[i + 1] - ay, x - ax, y - ay
            local k = clamp((ex * dx + ey * dy) / (dx * dx + dy * dy), 0, 1)
            local ox, oy = ex - dx * k, ey - dy * k
            local d = ox * ox + oy * oy
            if d < nearest then
                nearest, reach = d, sqrt(d)
                s = (i - 1 + k) * STEP
                side = if dx * oy - dy * ox < 0 then -1 else 1
            end
        end
        if about then piece(clamp(floor(about / STEP) + 1, 1, ways - 1)) end
        local i = 1
        while i < ways do
            local ex, ey = x - wx[i], y - wy[i]
            local d = sqrt(ex * ex + ey * ey)
            if d - STEP < reach then piece(i) end
            i += max(1, floor((d - reach) / STEP))
        end
        return s, side * reach
    end
    g.way_at, g.half_at, g.bed_at, g.along_way = way_at, half_at, bed_at, along_way

    local function knot(k, s)
        local at = clamp(s / KNOT, 0, #k - 1.001)
        local i = floor(at)
        return k[i + 1] + (k[i + 2] - k[i + 1]) * smooth(at - i)
    end

    local function lay_way()
        wx, wy, wh, ways = best.x, best.y, best.half, #best.x
        local z = SIZES[size]
        local len = (ways - 1) * STEP
        head, edge = END + 4, len - END - 2
        g.head, g.edge, g.width, g.long = head, edge, z.wide, len
        for i = 1, ways do
            local s = (i - 1) * STEP
            if s < head + 7 or s > edge - 3 then wh[i] = max(wh[i], z.wide / 2 - 1) end
        end
        for i = 2, ways do wh[i] = max(wh[i], wh[i - 1] - 1.8) end
        for i = ways - 1, 1, -1 do wh[i] = max(wh[i], wh[i + 1] - 1.8) end
        for i = 1, ways do
            local s = (i - 1) * STEP
            if wh[i] <= TIGHT / 2 + 0.4 and s >= head and s <= edge then
                local last = g.narrows[#g.narrows]
                if not last or s - last.s1 > STEP + 0.1 then last = { s0 = s, s1 = s }; table.insert(g.narrows, last) end
                last.s1 = s
            end
        end
        for i = #g.narrows, 1, -1 do if g.narrows[i].s1 - g.narrows[i].s0 < 15 then table.remove(g.narrows, i) end end
        drop = clamp(high - low - BED - ARCH - THICK - 1.5, 0, min(10, 0.055 * (edge - head)))
        if drop > 2.5 then rapid[1] = head + (edge - head) * dice:within(0.22, if drop > 6 then 0.4 else 0.7) end
        if drop > 6 then rapid[2] = head + (edge - head) * dice:within(0.6, 0.8) end
        for i = 1, ways do wz[i] = -bed_at((i - 1) * STEP) end
        local tall = high - low - BED - drop - 3              -- over the bed where it is highest
        for k = 1, 2 do
            local s = 0
            while s < len + 2 * KNOT do
                table.insert(thick[k], 5.2 + (z.wall - 5.2) * dice:unit())
                table.insert(rim[k], min(tall, if half_at(s) < z.wide / 2 - 1.5 then dice:within(12.5, 22) else dice:within(8.5, 19)))   -- (high about the tight ones)
                table.insert(shelf[k], dice:unit())
                s += KNOT
            end
        end
        -- Ways out to the sides.
        for k = 1, 2 do
            local s = dice:within(18, 48)
            while s < edge - 8 do
                if half_at(s) > z.wide / 2 - 1.5 then table.insert(gaps, { side = k, s = s }) end
                s += dice:within(44, 76)
            end
        end
    end

    -- ---- what there is to find

    local function ahead(s)                                   -- the way it goes there, level
        local d = (way_at(s + 2)) - (way_at(s - 2))
        return unit(V(d.x, d.y, 0))
    end
    local function flat(a, b) return hypot(a.x - b.x, a.y - b.y) end

    local necks, neck_s = {}, 0
    -- Tunnels through the necks between two bends: those from one place on the river to all others.
    local function look_for_necks(s1)
        local z = SIZES[size]
        local a, h1 = way_at(s1)
        local w1 = ahead(s1)
        local s2 = s1 + 32
        while s2 < edge - 8 do
            local b, h2 = way_at(s2)
            local d = flat(a, b)
            if d > h1 + h2 + 40 then
                -- (so far off that the next ones are as well)
            elseif d >= h1 + h2 + 9 then
                local go = unit(V(b.x - a.x, b.y - a.y, 0))
                local c1 = abs(w1.x * go.y - w1.y * go.x)
                if c1 >= 0.6 then
                    local w2 = ahead(s2)
                    local c2 = abs(w2.x * go.y - w2.y * go.x)
                    local ok = c2 >= 0.6
                    local k = h1 + 1
                    while k < d - h2 - 1 and ok do
                        local px, py = a.x + go.x * k, a.y + go.y * k
                        local at, off = along_way(px, py)
                        ok = abs(off) >= min(half_at(at) + CUT + 1.5, k - 0.5, d - k - 0.5) and edge_room(px, py) > CUT + 6 and hypot(px - hx, py - hy) > z.home + HOME_OFF + CUT + 6
                        k += 2
                    end
                    k = 0.25
                    while k < 0.8 and ok do                   -- and covered: rock all over its middle
                        local m = h1 + (d - h1 - h2) * k
                        local at, off = along_way(a.x + go.x * m, a.y + go.y * m)
                        ok = abs(off) > half_at(at) + (if k == 0.5 then 5.0 else 2.2)
                        k += 0.25
                    end
                    if ok then
                        local from, to = a + go * h1, b - go * h2
                        from, to = V(from.x, from.y, -(bed_at(s1) + 2)), V(to.x, to.y, -(bed_at(s2) + 2))
                        if abs(from.z - to.z) <= 0.35 * flat(from, to) then
                            local mid = (from + to) * 0.5
                            table.insert(necks, { q = (c1 + c2) * 8 + (s2 - s1) * 0.06 - d * 0.15 + dice:within(0, 6), kind = "tunnel", s = s1, s2 = s2, a = from, b = to,
                                half = flat(from, to) / 2, floor = -mid.z, roof = -mid.z + CUT_HIGH, at = mid - V(0, 0, CUT_HIGH * 0.45), way = go, wide = CUT })
                        end
                    end
                end
            end
            s2 += STEP
        end
    end

    local function lay_finds()
        local z = SIZES[size]
        local finds = g.finds
        table.sort(necks, function(a, b) return a.q > b.q end)
        for _, n in necks do
            local ok = #finds < 4
            for _, o in finds do
                ok = ok and near_segment(o.a, o.b, n.at) > 18 and near_segment(n.a, n.b, o.at) > 18 and min(abs(o.s - n.s), abs(o.s2 - n.s), abs(o.s - n.s2), abs(o.s2 - n.s2)) > 15
            end
            if ok then table.insert(finds, n) end
        end
        -- Arches, and long covered stretches of the tight parts.
        local long = edge - head
        local want, arches = clamp(floor(long / 42), 1, 6), 0
        local caves = clamp(floor(long / 90), 0, 3)
        for i = 0, 159 do
            if arches >= want then break end
            local cave = caves > 0
            local a = { kind = if cave then "cave" else "arch", s2 = 0, a = V(0, 0, 0), b = V(0, 0, 0) }
            a.half = if cave then dice:within(8.5, 14) else dice:within(2.6, 4.2)
            a.s = dice:within(head + 11 + a.half, edge - 5 - a.half)
            if i > 80 then caves = 0 end
            local half = half_at(a.s)
            local ok = a.s + a.half < edge - 4
            if cave then
                local s = a.s - a.half
                while s <= a.s + a.half do
                    ok = ok and half_at(s) < TIGHT / 2 + 0.5
                    s += STEP
                end
            end
            local tall = if cave then CAVE else ARCH
            for _, o in finds do
                local neck = o.kind == "tunnel"
                local least = if neck then 11 else 14 + o.half
                ok = ok and abs(o.s - a.s) > least + a.half and (not neck or abs(o.s2 - a.s) > least + a.half)
            end
            for _, r in rapid do ok = ok and abs(r - a.s) > 5 + a.half * 0.6 end
            -- Something for it to stand on, on both sides.
            for k = -1, 1 do
                if not ok then break end
                local at, at_half = way_at(a.s + k * a.half)
                local go = ahead(a.s + k * a.half)
                for e = -1, 1, 2 do
                    local p = at + V(-go.y, go.x, 0) * (e * (at_half + 4))
                    local _, off = along_way(p.x, p.y)
                    ok = ok and edge_room(p.x, p.y) > 2.2 and flat(p, land.home) > z.home + HOME_OFF + 3.2 and abs(off) > at_half + 2
                end
            end
            if ok then
                local w = way_at(a.s)
                a.floor, a.roof = -w.z, -w.z + tall
                a.at, a.way, a.wide = w - V(0, 0, tall * 0.55), ahead(a.s), half
                table.insert(finds, a)
                arches += 1
                caves -= 1
            end
        end
        table.sort(finds, function(a, b) return a.s < b.s end)
    end

    -- ---- the ground in cells

    local cells, corners, line = {}, {}, {}
    local bins, nx, ny = {}, 0, 0                             -- squares of SPACE, each with the first of the cells whose points are in it
    local known = {}                                          -- corners by their three cells

    -- A cell's point, unless another is nearer to it than that.
    local function lay_cell(x, y, apart, s, off)
        if x < x0 or y < y0 then return end
        local i, k = floor((x - x0) / SPACE), floor((y - y0) / SPACE)
        if i >= nx or k >= ny or #cells > 32000 then return end
        for a = max(0, i - 1), min(nx - 1, i + 1) do
            for b = max(0, k - 1), min(ny - 1, k + 1) do
                local o = bins[a * ny + b + 1]
                while o > 0 do
                    local c = cells[o]
                    local dx, dy = c.x - x, c.y - y
                    if sqrt(dx * dx + dy * dy) < apart then return end
                    o = c.more
                end
            end
        end
        if not s then s, off = along_way(x, y) end
        local at = i * ny + k + 1
        table.insert(cells, { x = x, y = y, s = s, off = off, more = bins[at], n = 0, room = 0, least = 0, top = 0, roof = 0, floor = 0, under = 0 })
        bins[at] = #cells
    end

    -- How far from the middle a wall's point is, for the wall to be a little farther out than what is clear.
    local function facing(half)
        local h = half + 0.55
        return if h < 5 then 2 * h else 2 * h - 0.55 * h
    end
    -- First those along the river, its walls' points facing its own across where the wall is to be, and along the tunnels.
    local function lay_banks()
        local a0, a1, b0, b1 = 1e9, -1e9, 1e9, -1e9
        for i = 1, ways do a0, a1, b0, b1 = min(a0, wx[i]), max(a1, wx[i]), min(b0, wy[i]), max(b1, wy[i]) end
        local by, brim = g.width / 2 + 34, 2 * SPACE
        x0, x1 = max(x0, a0 - by) - brim, min(x1, a1 + by) + brim
        y0, y1 = max(y0, b0 - by) - brim, min(y1, b1 + by) + brim
        nx, ny = ceil((x1 - x0) / SPACE) + 1, ceil((y1 - y0) / SPACE) + 1
        bins = table.create(nx * ny, 0)
        local len = (ways - 1) * STEP
        for walls = 0, 1 do
            local s = 0
            while s <= len do
                local p, half = way_at(s)
                local go = unit((way_at(s + 1.5)) - (way_at(s - 1.5)))
                local side = unit(V(-go.y, go.x, 0))
                local h = half + 0.55
                if walls == 0 then
                    local x = p.x + dice:within(-0.2, 0.2)
                    lay_cell(x, p.y + dice:within(-0.2, 0.2), 2.2)
                    if h >= 5 then for e = -1, 1, 2 do lay_cell(p.x + side.x * e * 0.55 * h, p.y + side.y * e * 0.55 * h, 2.2) end end
                else
                    for e = -1, 1, 2 do
                        local out = e * (facing(half) + dice:within(0, 0.6))
                        local q = p + side * out + go * dice:within(-0.6, 0.6)
                        local at, off = along_way(q.x, q.y, s)
                        if abs(off) >= facing(half_at(at)) - 0.35 then lay_cell(q.x, q.y, 2.9, at, off) end
                    end
                end
                s += if walls == 1 then 3.6 else 4.5
            end
            for _, a in g.finds do
                if a.kind == "tunnel" then
                    local side, t = V(-a.way.y, a.way.x, 0), 1.5
                    while t < 2 * a.half - 1 do
                        for e = -1, 1, if walls == 1 then 2 else 3 do
                            local q = a.a + a.way * t + side * (if walls == 1 then e * (2 * CUT + 0.8) else 0)
                            local at, off = along_way(q.x, q.y)
                            if abs(off) >= facing(half_at(at)) - 0.35 then lay_cell(q.x, q.y, if walls == 1 then 2.9 else 2.4, at, off) end
                        end
                        t += if walls == 1 then 3.6 else 4.4
                    end
                end
            end
        end
    end
    -- Then all the rest, wherever there is room for one more: one row of it.
    local function lay_row(row)
        local by, len = SPACE / 2, (ways - 1) * STEP
        local about = nil
        for j = 0, floor((y1 - y0) / by) - 1 do
            local x = x0 + (row + dice:unit()) * by
            local y = y0 + (j + dice:unit()) * by
            local ok = true
            for _, a in g.finds do
                if ok and a.kind == "tunnel" then
                    local dx, dy = x - a.a.x, y - a.a.y
                    local t, o = dx * a.way.x + dy * a.way.y, dy * a.way.x - dx * a.way.y
                    ok = t < -1 or t > 2 * a.half + 1 or abs(o) > 2 * CUT + 0.4
                end
            end
            if ok then
                local at, off = along_way(x, y, about)
                about = at
                if not (abs(off) < facing(half_at(at)) - 0.35 and at > 0.1 and at < len - 0.1) then lay_cell(x, y, 4.0, at, off) end
            end
        end
    end

    local function cell_at(x, y)
        local i, k = floor((x - x0) / SPACE), floor((y - y0) / SPACE)
        local nearest, least = nil, 1e18
        for by = 1, 3 do
            for a = max(0, i - by), min(nx - 1, i + by) do
                for b = max(0, k - by), min(ny - 1, k + by) do
                    if by == 1 or max(abs(a - i), abs(b - k)) >= by then
                        local o = bins[a * ny + b + 1]
                        while o > 0 do
                            local c = cells[o]
                            local dx, dy = c.x - x, c.y - y
                            local d = dx * dx + dy * dy
                            if d < least then least, nearest = d, o end
                            o = c.more
                        end
                    end
                end
            end
            if least <= by * by * SPACE * SPACE then break end
        end
        return nearest
    end

    local px, py, ps, qx, qy, qs = {}, {}, {}, {}, {}, {}
    -- All that is nearer to its point than to any other.
    local function shape_cell(which)
        local c = cells[which]
        if c.n ~= 0 then return end
        c.n = -1
        local cx, cy = c.x, c.y
        local n, far = 4, 3 * SPACE                           -- (its corners no farther off than half of that)
        px[1], py[1], ps[1], px[2], py[2], ps[2] = -far, -far, 0, far, -far, 0
        px[3], py[3], ps[3], px[4], py[4], ps[4] = far, far, 0, -far, far, 0
        local out = far * 1.4143                              -- (its farthest corner: a point twice as far off cuts nothing of it)
        local ci, cj = floor((cx - x0) / SPACE), floor((cy - y0) / SPACE)
        for by = 0, 3 do
            for i = max(0, ci - by), min(nx - 1, ci + by) do
                for j = max(0, cj - by), min(ny - 1, cj + by) do
                    local o = if max(abs(i - ci), abs(j - cj)) < by then 0 else bins[i * ny + j + 1]
                    while o > 0 do
                        local e = cells[o]
                        if o ~= which then
                            local ex, ey = e.x - cx, e.y - cy
                            local half = (ex * ex + ey * ey) / 2
                            if half < out * out * 2 then
                                local m, cut = 0, false
                                local da = px[1] * ex + py[1] * ey - half
                                for k = 1, n do
                                    local b = if k < n then k + 1 else 1
                                    local ax, ay = px[k], py[k]
                                    local db = px[b] * ex + py[b] * ey - half
                                    if da <= 0 then m += 1; qx[m], qy[m], qs[m] = ax, ay, ps[k] end
                                    if (da <= 0) ~= (db <= 0) then
                                        local t = da / (da - db)
                                        m += 1
                                        qx[m], qy[m], qs[m] = ax + (px[b] - ax) * t, ay + (py[b] - ay) * t, if da <= 0 then o else ps[k]
                                        cut = true
                                    end
                                    da = db
                                end
                                if cut then
                                    n = m
                                    px, qx, py, qy, ps, qs = qx, px, qy, py, qs, ps
                                    local r = 0
                                    for k = 1, n do r = max(r, px[k] * px[k] + py[k] * py[k]) end
                                    out = sqrt(r)
                                end
                            end
                        end
                        o = e.more
                    end
                end
            end
        end
        if n < 3 or n > 14 or out > far / 2 then return end
        for k = 1, n do if ps[k] == 0 then return end end
        local least = abs(c.off)
        local room = least - half_at(c.s)
        c.corner, c.next = {}, {}
        for k = 1, n do
            local a, b = ps[if k > 1 then k - 1 else n], ps[k]
            local i1, i2, i3 = which, a, b
            if i1 > i2 then i1, i2 = i2, i1 end
            if i2 > i3 then i2, i3 = i3, i2 end
            if i1 > i2 then i1, i2 = i2, i1 end
            local key = (i1 * 32768 + i2) * 32768 + i3
            local v = known[key]
            local kx, ky = cx + px[k], cy + py[k]
            if not v then
                v = #corners + 1
                known[key] = v
                local s, off = along_way(kx, ky, c.s)
                corners[v] = { x = kx, y = ky, s = s, off = off, cell = { i1, i2, i3 }, h = { 0, 0, 0, 0, 0, 0 }, count = { 0, 0, 0, 0, 0, 0 }, at = {} }
            end
            c.corner[k], c.next[k] = v, b
            -- Along its side too: a bend may come nearer to the middle of that than to its ends.
            local w, e = corners[v], if k < n then k + 1 else 1
            least = min(least, abs(w.off))
            room = min(room, abs(w.off) - half_at(w.s))
            for i = 1, 3 do
                local s, off = along_way(kx + (px[e] - px[k]) * i / 4, ky + (py[e] - py[k]) * i / 4, w.s)
                least = min(least, abs(off))
                room = min(room, abs(off) - half_at(s))
            end
        end
        c.least, c.room, c.n = least, room, n
    end

    -- Room for something solid there: all of it inside the field and clear of the take-off.
    local function allowed(c)
        if c.n < 3 then return false end
        if c.allowed ~= nil then return c.allowed end
        local clear, home = SIZES[size].home + HOME_OFF, V(hx, hy, 0)
        local ok = true
        for k = 1, c.n do
            local v, w = corners[c.corner[k]], corners[c.corner[if k < c.n then k + 1 else 1]]
            if edge_room(v.x, v.y) < 0 or edge_room((v.x + w.x) / 2, (v.y + w.y) / 2) < 0 or near_segment(V(v.x, v.y, 0), V(w.x, w.y, 0), home) < clear then ok = false; break end
        end
        c.allowed = ok
        return ok
    end

    -- What of a cell is rock. True: that took some time.
    local function fill_cell(which)
        local c = cells[which]
        local wall = SIZES[size].wall
        local off, half = abs(c.off), half_at(c.s)
        if off > half + wall + SPACE + 10 then return false end
        shape_cell(which)
        if c.n < 3 then return true end
        local in_gorge, ok = c.room < 0, allowed(c)
        local side, bed = if c.off > 0 then 2 else 1, bed_at(c.s)
        if not in_gorge and ok and c.s > head - 6 and c.s < edge + 1 then
            local deep = knot(thick[side], c.s)
            local gap = false
            for _, o in gaps do gap = gap or (o.side == side and abs(o.s - c.s) < 7.5) end
            if not gap and off < half + deep then
                c.fill = MASS
                local inner = min(off - half, half + deep - off)
                c.top = bed + knot(rim[side], c.s) - 5 * (max(0, off - half - 3) / wall) ^ 2 + dice:within(-1.3, 1.3)
                -- A shelf at the river's side here and there, low enough to see over.
                if half > g.width / 2 - 1.5 and knot(shelf[side], c.s) < 0.33 and off < half + 5 then c.top = bed + dice:within(3.2, 5.2) end
                c.under = bed - 2.5 - clamp(inner, 0, 7) * 0.75 - dice:within(0, 2.5)
            end
        end
        if not ok then return true end
        -- Under what spans the river, and through what a tunnel is cut through.
        for _, a in g.finds do
            if a.kind ~= "tunnel" then
                local by = abs(c.s - a.s)
                if by <= a.half + 5 and off <= half + 8 then
                    local k = min(1, off / half)
                    local roof = a.roof + 0.4 + 2.4 * (1 - k * k) + dice:within(0, 0.5)
                    local top = roof + THICK + (if a.kind == "cave" then dice:within(0.3, 3.0) else dice:within(0.2, 1.2))
                    if in_gorge and by < a.half then
                        c.fill, c.roof, c.top = SPAN, roof, top
                    elseif not in_gorge then
                        if not c.fill then c.fill = MASS; c.under = bed - dice:within(4, 7) end
                        if c.fill == MASS then c.top = max(c.top, top - 1 - (if by > a.half then dice:within(1, 4) else 0)) end
                    end
                end
            elseif c.room >= -1.6 then
                local go, ax, ay = a.way, c.x - a.a.x, c.y - a.a.y
                local t, aside, len = ax * go.x + ay * go.y, ay * go.x - ax * go.y, 2 * a.half
                if t >= -4 and t <= len + 4 and abs(aside) <= CUT + 6.5 then
                    local near, lo, hi = abs(aside), aside, aside
                    for k = 1, c.n do
                        local v = corners[c.corner[k]]
                        local e = (v.y - a.a.y) * go.x - (v.x - a.a.x) * go.y
                        near, lo, hi = min(near, abs(e)), min(lo, e), max(hi, e)
                    end
                    if not (in_gorge and (t < 2.5 or t > len - 2.5)) then
                        local base = -(a.a.z + (a.b.z - a.a.z) * clamp(t / len, 0, 1))
                        if near < CUT or lo * hi < 0 then
                            local o = min(1, abs(aside) / CUT)
                            c.fill = if in_gorge then SPAN else TUNNEL       -- (a corner of it over the river's side: a roof alone)
                            c.floor = base
                            c.roof = base + CUT_HIGH + 0.2 + 1.1 * (1 - o * o)
                            c.top = max(c.top, c.roof + THICK + dice:within(0.2, 2.2))
                            c.under = min(base, bed) - dice:within(4.2, 6.5)
                        elseif not in_gorge and c.fill ~= TUNNEL then
                            if not c.fill then c.fill = MASS; c.under = min(base, bed) - dice:within(3.5, 6) end
                            c.top = max(c.top, base + CUT_HIGH + THICK + dice:within(-1.5, 1))
                        end
                    end
                end
            end
        end
        return true
    end

    -- No slits: a gap between two pieces of land that is too narrow to fly through is filled.
    local slits = {}
    local function open(c)                                    -- no land beside it, or the river's own way
        if c.n < 3 or c.room < 0 then return true end
        for _, o in c.next do if cells[o].fill then return false end end
        return true
    end
    local function look_for_slit(which)
        local c = cells[which]
        if c.n < 3 or c.fill or c.room < 0 or open(c) then return false end
        for _, o in c.next do shape_cell(o) end
        local fine, around = false, 0
        for _, o in c.next do
            if cells[o].fill then around += 1 elseif open(cells[o]) then fine = true end
        end
        if not fine and around > 1 and allowed(c) then table.insert(slits, which) end
        return true
    end
    local function fill_slits()
        for _, which in slits do
            local c, top, under, n = cells[which], 0, 0, 0
            for _, k in c.next do
                local o = cells[k]
                if o.fill == MASS or o.fill == TUNNEL then top += o.top; under += o.under; n += 1 end
            end
            if n > 0 then c.fill, c.top, c.under = MASS, top / n, under / n end
        end
        local any = #slits > 0
        slits = {}
        return any
    end

    -- Spires, and islets with a house or a few trees on them, where there is still room about.
    local lands, rocks = nil, 0
    local function one_more_rock(i)
        if not lands then
            lands = {}
            for k, c in cells do if c.fill then table.insert(lands, c) end end
        end
        local which = dice:next() % #cells + 1
        local e = cells[which]
        local off, half = abs(e.off), half_at(e.s)
        if off < half + 3 or off > half + 32 then return end
        shape_cell(which)
        if e.fill or not allowed(e) then return end
        local islet = i % 5 < 2
        local least = (if islet then SPACE * 1.6 else SPACE * 0.6) + 11.5 + SPACE * 0.6
        for _, o in lands do
            local dx, dy = o.x - e.x, o.y - e.y
            if dx * dx + dy * dy < least * least then return end
        end
        for _, a in g.finds do
            if a.kind == "tunnel" and near_segment(V(a.a.x, a.a.y, 0), V(a.b.x, a.b.y, 0), V(e.x, e.y, 0)) <= 16 then return end
        end
        local bed = low + BED + drop * 0.5
        if not islet then
            e.fill = SPIRE
            table.insert(lands, e)
            e.top = min(high - 4.5, bed + dice:within(5, 20))
            e.under = max(low, e.top - dice:within(11, 19))
            -- Two or three of them together, each broken off at a height of its own.
            local k = dice:next() % e.n
            for _ = 1, dice:next() % 3 do
                local o = e.next[k + 1]
                shape_cell(o)
                local c = cells[o]
                if allowed(c) and c.room >= 0 then
                    if not c.fill then table.insert(lands, c) end
                    c.fill = SPIRE
                    c.top = e.top - dice:within(1, 5)
                    c.under = max(low, c.top - dice:within(6, 13))
                end
                k = (k + 1) % e.n
            end
        else
            local top = min(high - 6, bed + dice:within(4, 13))
            for k = 0, e.n do
                local o = if k == 0 then which else e.next[k]
                shape_cell(o)
                local c = cells[o]
                if allowed(c) and c.room >= 0 then
                    if not c.fill then table.insert(lands, c) end
                    c.fill = MASS
                    c.top = top + (if k == 0 then 0.6 else dice:within(-0.7, 0.4))
                    c.under = top - (if k == 0 then dice:within(7, 10) else dice:within(2.5, 4.5))
                end
            end
        end
        rocks += 1
    end

    -- What the cells are to be, as heights of their corners: one for all the cells that meet there.
    local function raise_cell(which)
        local e = cells[which]
        local shaped = false
        if e.n < 1 and abs(e.off) < river + 6 then shape_cell(which); shaped = true end
        if e.n < 3 then return shaped end
        local span = e.fill == SPAN
        if e.s > head - 2.5 and e.s < edge and (not e.fill or span) then
            e.bed = e.least < river + 1
            if not e.fill and e.room < 0 then                 -- (and a landing before each end of a tunnel)
                for _, a in g.finds do
                    if a.kind == "tunnel" then e.bed = e.bed or min(hypot(a.a.x - e.x, a.a.y - e.y), hypot(a.b.x - e.x, a.b.y - e.y)) < 8 end
                end
            end
        end

        if e.fill then
            e.top = min(e.top, high - 0.3)

            if span or e.fill == TUNNEL then
                e.roof = min(e.roof, high - 4)
                e.top = max(e.top, e.roof + 3)
                e[ROOF] = e.roof
            end
            if not span then e.under = clamp(e.under, low + 0.02, max(low + 0.05, (if e.fill == TUNNEL then e.floor else e.top) - 3)); e[UNDER] = e.under end
            if e.fill == TUNNEL then e[FLOOR] = e.floor end
            e[TOP] = e.top
        end
        if e.bed then
            e.bed_top = bed_at(e.s)
            e[BED_TOP], e[BED_UNDER] = e.bed_top, max(low + 0.02, e.bed_top - dice:within(3.6, 5.2))
        end
        for _, k in e.corner do
            local v = corners[k]
            for i = 1, 6 do
                local h = e[i]
                if h then v.h[i] += h; v.count[i] += 1 end
            end
        end
        return true
    end
    local function raise_corner(v)
        local h, has = v.h, v.count
        for i = 1, 6 do if has[i] > 0 then h[i] /= has[i] end end
        if has[TOP] > 0 then
            h[TOP] += dice:within(-0.35, 0.35)
            if has[ROOF] > 0 then h[TOP] = max(h[TOP], h[ROOF] + 2.6) end
            h[TOP] = min(h[TOP], high - 0.3)
        end
        if has[UNDER] > 0 then
            local over = h[TOP]
            if has[ROOF] > 0 then over = min(over, h[ROOF]) end
            if has[FLOOR] > 0 then over = min(over, h[FLOOR]) end
            h[UNDER] = max(low, min(h[UNDER] + dice:within(-0.6, 0.6), over - 2))
        end
        if has[BED_TOP] > 0 then
            local off = abs(v.off)
            h[BED_TOP] = bed_at(v.s) + clamp((off - river - 0.3) * 0.45, 0, 1) * dice:within(0.5, 1.1)
            h[BED_UNDER] = max(low, h[BED_UNDER] + clamp(off * 0.28, 0, 1.8))
        end
    end

    -- A corner's points from the top down: drawn in from the corner towards the rock, each a little its own way, so
    -- that a wall is never flat. Never out of the cells whose rock it is.
    local function line_corner(which)
        local v = corners[which]
        local h, has, at = v.h, v.count, v.at
        local place = V(v.x, v.y, 0)
        local c1, c2, c3 = cells[v.cell[1]], cells[v.cell[2]], cells[v.cell[3]]
        local around = { c1, c2, c3 }
        -- The way in, and how far, where those of the three cells are rock.
        local function inward(a, b, c)
            local n = (if a then 1 else 0) + (if b then 1 else 0) + (if c then 1 else 0)
            if n == 0 or n == 3 then return V(0, 0, 0) end
            local one = if a then 1 elseif b then 2 else 3
            local e = around[one]
            if n == 1 then
                local d = V(e.x, e.y, 0) - place
                return d * (if e.fill == SPIRE then 0.80 else min(0.5, 2.3 / norm(d)))
            end
            local two = v.cell[if c then 3 else 2]
            for k = 1, e.n do
                if e.next[k] == two then
                    local o = corners[if e.corner[k] == which then e.corner[if k < e.n then k + 1 else 1] else e.corner[k]]
                    local d = V(o.x, o.y, 0) - place
                    return d * min(0.42, 2.0 / max(1e-6, norm(d)))
                end
            end
            return V(0, 0, 0)
        end
        local function put(way, k, up)
            table.insert(line, V(v.x + way.x * k, v.y + way.y * k, -up))
        end
        local function rock(c, up)
            if c.fill and up < h[TOP] and up > (if c.fill == SPAN or c.fill == TUNNEL then h[ROOF] else h[UNDER]) then return true end
            return c.fill == TUNNEL and up < h[FLOOR] and up > h[UNDER]
        end
        if has[TOP] > 0 then
            local stop = {}
            for i = TOP, UNDER do if has[i] > 0 then table.insert(stop, i) end end
            local top = h[TOP]
            local deep = max(1, top - h[stop[#stop]])
            local spire = c1.fill == SPIRE or c2.fill == SPIRE or c3.fill == SPIRE
            local before, set_before = V(0, 0, 0), nil
            for i, kind in stop do
                local a = h[kind]
                local r1, r2, r3, set, b = false, false, false, nil, a
                if i < #stop then
                    b = h[stop[i + 1]]
                    local m = (a + b) / 2
                    r1, r2, r3 = rock(c1, m), rock(c2, m), rock(c3, m)
                    set = (if r1 then 1 else 0) + (if r2 then 2 else 0) + (if r3 then 4 else 0)
                end
                local way = if set then inward(r1, r2, r3) else V(0, 0, 0)
                local r = dice:unit()
                at[kind] = #line + 1
                if i == 1 then put(way, if spire then 0.05 + 0.2 * r else 0.28 * r, a)
                elseif set and set ~= set_before then put(way, 0, a)          -- (a cell more or less from here on: they meet at the corner itself)
                else put(before, if spire then 1 else 0.55 + 0.45 * r, a) end
                if not set then break end
                local from, wall = a, set ~= 7
                if i == 1 and wall and a - b > 3.5 then                       -- the turf's hem
                    from = a - dice:within(0.8, 2.0)
                    put(way, if spire then 0.10 + 0.2 * dice:unit() else 0.12 + 0.3 * dice:unit(), from)
                end
                local m = if wall then clamp(round((from - b) / 4.4), 1, 7) else 1
                -- At the river's bank it comes out to it: no slit between them.
                local bank = if wall and has[BED_TOP] > 0 and h[BED_TOP] < from - 1 and h[BED_TOP] > b + 0.6 then h[BED_TOP] else nil
                local foot = if bank then clamp(round((from - bank) / (from - b) * m), 1, max(1, m - 1)) else -1
                for k = 1, max(m, foot + 1) - 1 do
                    if k == foot then
                        put(way, 0.02, bank)
                    else
                        local up = from + (b - from) * (k + dice:within(-0.22, 0.22)) / m
                        if foot > 0 then up = if k < foot then max(up, bank + 0.5) else min(up, bank - 0.3) end
                        local d = (top - up) / deep
                        put(way, if spire then 0.10 + 0.25 * dice:unit() + 0.55 * d * d else 0.08 + 0.55 * dice:unit() + 0.37 * d * d, up)
                    end
                end
                before, set_before = way, set
            end
        end
        if has[BED_TOP] > 0 then
            local way = inward(c1.bed, c2.bed, c3.bed)
            local a, b = h[BED_TOP], h[BED_UNDER]
            at[BED_TOP] = #line + 1
            local back = 0                                    -- (the bed may be laid nearer to the field's edge than rock is: back from it)
            while back < 1.5 and edge_room(v.x + way.x * back, v.y + way.y * back) < 0 do back += 0.1 end
            put(way, max(back, 0.15 * dice:unit()), a)
            local k = max(back, 0.05 + 0.35 * dice:unit())
            put(way, k, a + (b - a) * dice:within(0.35, 0.6))
            at[BED_UNDER] = #line + 1
            put(way, max(back, 0.6 + 0.4 * dice:unit()), b)
        end
    end

    -- ---- its faces: three corners each, the way it looks, its colour in the light, how light each corner is

    local fa, fb, fd, fn, fc, k1, k2, k3, wet, side_of = {}, {}, {}, {}, {}, {}, {}, {}, {}, {}
    local faces = 0
    g.face = { a = fa, b = fb, d = fd, n = fn, c = fc, k1 = k1, k2 = k2, k3 = k3, wet = wet, side_of = side_of }
    local stacks = {}                                         -- what is solid over each cell: { cell, x, y, r, slabs }
    g.stacks = stacks

    local function put_face(a, b, d, way, base, ka, kb, kd, lean)
        local x = cross(b - a, d - a)
        if norm(x) < 1e-6 then return false end               -- (nothing of it)
        local n = unit(x)
        faces += 1
        if dot(n, way) < 0 then
            n = n * -1
            fa[faces], fb[faces], fd[faces], k1[faces], k2[faces], k3[faces] = a, d, b, ka, kd, kb
        else
            fa[faces], fb[faces], fd[faces], k1[faces], k2[faces], k3[faces] = a, b, d, ka, kb, kd
        end
        fn[faces] = n
        local c = u.vary(base, dice, 0.055)
        local lx, ly = dice:within(-lean, lean), dice:within(-lean, lean)
        fc[faces] = u.shade(c, unit(n + V(lx, ly, dice:within(-lean, lean))))
        wet[faces] = 0
        return true
    end
    local function worn(p) return 1 + 0.13 * sin(p.x * 0.43 + p.z * 0.31 + 0.7) * cos(p.y * 0.39 - p.z * 0.27) end
    local STEEP, OVER, BELOW, PATH = lerp(WARM_ROCK, PALE, 0.2), lerp(WARM_ROCK, DIM, 0.45), lerp(DEEP, WARM_ROCK, 0.25), lerp(SAND, CLAY, 0.5)

    local function build_cell(which)
        local c = cells[which]
        if c.n < 3 or not (c.fill or c.bed) then return false end
        local n = c.n
        local st = { cell = c, x = c.x, y = c.y, r = 0, slabs = {} }
        for k = 1, n do
            local v = corners[c.corner[k]]
            st.r = max(st.r, hypot(v.x - c.x, v.y - c.y))
        end
        local function at(k, kind) return corners[c.corner[if k > n then 1 else k]].at[kind] end
        -- A wall down one side of it, from one corner's points to the next one's.
        local function wall(side, i0, i1, j0, j1, dark, is_bed)
            local v, w = corners[c.corner[side]], corners[c.corner[if side < n then side + 1 else 1]]
            local mx, my = (v.x + w.x) / 2, (v.y + w.y) / 2
            local out = V(mx - c.x, my - c.y, 0)
            local top = if is_bed then c.bed_top else (-line[v.at[TOP]].z - line[w.at[TOP]].z) / 2
            local function light(p) return dark * worn(p) * (1.04 - 0.34 * clamp((top + p.z) / 26, 0, 1)) end
            local i, j = i0, j0
            local a, b = line[i], line[j]
            local ka, kb = light(a), light(b)
            local za, zb = a.z, b.z
            local la, lb = max(1e-6, line[i1].z - za), max(1e-6, line[j1].z - zb)
            local dip = 1.6 * sin(mx * 0.05) + 1.4 * sin(my * 0.06)
            while i < i1 or j < j1 do
                -- The next of the two that is the higher one, as a part of its way down.
                local left = j >= j1 or (i < i1 and (line[i + 1].z - za) / la <= (line[j + 1].z - zb) / lb)
                local d = if left then line[i + 1] else line[j + 1]
                local h = -(a.z + b.z + d.z) / 3
                local deep = top - h
                local base
                if not is_bed and deep < 1.15 then base = lerp(GRASS, EARTH, clamp(deep * 0.75, 0.15, 0.8))
                else
                    -- Beds in the rock, warmer and paler by turns, that dip as they go.
                    local bed = sin(h * 0.95 + dip)
                    base = lerp(WARM_ROCK, ROCK, clamp(0.25 + deep / 40, 0, 0.7))
                    base = lerp(base, if bed > 0 then PALE else CLAY, 0.30 * abs(bed))
                    base = lerp(base, DEEP, clamp((deep - 10) / 26, 0, 0.6))
                    if is_bed then base = lerp(base, DEEP, 0.25) end
                end
                local kd = light(d)
                put_face(a, b, d, out, base, ka, kb, kd, 0.30)
                if left then i += 1; a, ka = d, kd else j += 1; b, kb = d, kd end
            end
        end
        local function slab(first)
            local lo, hi = 1e9, -1e9
            for i = first, faces do
                lo = min(lo, -fa[i].z, -fb[i].z, -fd[i].z)
                hi = max(hi, -fa[i].z, -fb[i].z, -fd[i].z)
            end
            table.insert(st.slabs, { first = first, last = faces, z0 = lo, z1 = hi })
        end
        local function mean(kind)
            local h = 0
            for k = 1, n do h -= line[at(k, kind)].z end
            return h / n
        end
        local function below(kind, z, base, ka, kb)           -- its underside, round its middle
            local m = V(c.x, c.y, -z)
            for k = 1, n do
                local b, d = line[at(k, kind)], line[at(k + 1, kind)]
                put_face(m, b, d, V(0, 0, 1), base, ka, worn(b) * kb, worn(d) * kb, 0.22)
            end
        end
        if c.fill then
            local first = faces + 1
            local over = c.fill == SPAN or c.fill == TUNNEL
            local own = if over then ROOF else UNDER
            for k = 1, n do
                local o = cells[c.next[k]]
                if not o.fill then wall(k, at(k, TOP), at(k, own), at(k + 1, TOP), at(k + 1, own), 1, false)
                elseif not over and (o.fill == SPAN or o.fill == TUNNEL) then
                    -- Between the neighbour's roof and its floor, by the points the two corners have for those (one may have none).
                    local to = if o.fill == TUNNEL then FLOOR else UNDER
                    local a0, a1, b0, b1 = at(k, ROOF), at(k, to), at(k + 1, ROOF), at(k + 1, to)
                    if a0 and a1 and b0 and b1 then wall(k, a0, a1, b0, b1, if o.fill == TUNNEL then 0.70 else 0.82, false) end
                end
            end
            local bottom = if over then max(c.roof, mean(ROOF)) + 0.4 else max(low, min(c.under, mean(UNDER)) - (if c.fill == SPIRE then 1.5 else 0.6))
            if over then below(own, bottom, OVER, 0.80, 0.86) else below(own, bottom, BELOW, 0.92, 0.9) end
            -- And its top: grass, but where it is steep, or a spire's.
            local top = max(min(high - 0.1, 0.4 * c.top + 0.6 * mean(TOP) + 0.15), bottom + 1.5)
            local a = V(c.x, c.y, -top)
            for k = 1, n do
                local b, d = line[at(k, TOP)], line[at(k + 1, TOP)]
                local m = (a + b + d) / 3
                local steep = abs(unit(cross(b - a, d - a)).z)
                local grass = lerp(GRASS, MEADOW, clamp(0.45 + 0.4 * sin(m.x * 0.12 + 1) * cos(m.y * 0.10) + 0.3 * sin(m.x * 0.35 + m.y * 0.2), 0, 1))
                put_face(a, b, d, UP, if steep < 0.70 then STEEP elseif steep < 0.82 then lerp(grass, CLAY, 0.35) else grass, 1.02, worn(b), worn(d), 0.10)
            end
            slab(first)
            c.top = top                                       -- (what stands on it stands here)
        end
        if c.fill == TUNNEL then                              -- the tunnel's floor, down to where the land ends
            local first = faces + 1
            for k = 1, n do
                local o = cells[c.next[k]]
                if not o.fill or o.fill == SPAN then wall(k, at(k, FLOOR), at(k, UNDER), at(k + 1, FLOOR), at(k + 1, UNDER), 0.92, false) end
            end
            below(UNDER, max(low, min(c.under, mean(UNDER)) - 0.6), BELOW, 0.92, 0.9)
            local a = V(c.x, c.y, -mean(FLOOR))
            for k = 1, n do
                local b, d = line[at(k, FLOOR)], line[at(k + 1, FLOOR)]
                put_face(a, b, d, UP, PATH, 0.74, 0.74 * worn(b), 0.74 * worn(d), 0.12)
            end
            slab(first)
        end
        if c.bed then
            local first = faces + 1
            for k = 1, n do
                if not cells[c.next[k]].bed then wall(k, at(k, BED_TOP), at(k, BED_UNDER), at(k + 1, BED_TOP), at(k + 1, BED_UNDER), 0.95, true) end
            end
            below(BED_UNDER, max(low, mean(BED_UNDER) - 0.8), lerp(DEEP, WARM_ROCK, 0.2), 0.92, 0.9)
            -- Its top cut along the river's sides: water, a strip of sand, and turf.
            local mid = V(c.x, c.y, -(bed_at(c.s) + clamp((abs(c.off) - river - 0.3) * 0.45, 0, 1) * 0.8))
            local cuts = { -river - 0.9, -river, river, river + 0.9 }
            for k = 1, n do
                local p, q = corners[c.corner[k]], corners[c.corner[if k < n then k + 1 else 1]]
                for part = 0, 4 do
                    local vp, vs, vo = { mid, line[p.at[BED_TOP]], line[q.at[BED_TOP]] }, { c.s, p.s, q.s }, { c.off, p.off, q.off }
                    for e = 0, 1 do
                        if #vp > 0 and not (if e == 1 then part == 4 else part == 0) then
                            local cut, keep = cuts[part + e], if e == 1 then -1 else 1
                            local wp, ws, wo, m = {}, {}, {}, 0
                            for i = 1, #vp do
                                local j = if i < #vp then i + 1 else 1
                                local da, db = (vo[i] - cut) * keep, (vo[j] - cut) * keep
                                if da >= 0 then m += 1; wp[m], ws[m], wo[m] = vp[i], vs[i], vo[i] end
                                if (da >= 0) ~= (db >= 0) then
                                    local x = da / (da - db)
                                    m += 1
                                    wp[m], ws[m], wo[m] = lerp(vp[i], vp[j], x), vs[i] + (vs[j] - vs[i]) * x, cut
                                end
                            end
                            vp, vs, vo = wp, ws, wo
                        end
                    end
                    for i = 3, #vp do
                        local water = part == 2 and (vs[1] + vs[i - 1] + vs[i]) / 3 > head - 2.2
                        local base = if water then WATER elseif part >= 1 and part <= 3 then SAND else lerp(GRASS, MEADOW, dice:unit() * 0.6)
                        if put_face(vp[1], vp[i - 1], vp[i], UP, base, 0.96, 1, 0.97, if water then 0.03 else 0.12) and water then
                            local falls = -fn[faces].z < 0.93
                            wet[faces] = if falls then 2 else 1
                            local c0 = u.vary(if falls then lerp(WATER, FOAM, 0.62) else lerp(WATER, FOAM, dice:unit() * 0.18), dice, 0.05)
                            fc[faces] = u.shade(c0, UP)
                            -- (for water: how far down the river each corner is, the streaks in it go by that)
                            local turned = fb[faces] ~= vp[i - 1]
                            side_of[faces] = V(vo[1], if turned then vo[i] else vo[i - 1], if turned then vo[i - 1] else vo[i])
                            k1[faces], k2[faces], k3[faces] = vs[1], if turned then vs[i] else vs[i - 1], if turned then vs[i - 1] else vs[i]
                        end
                    end
                end
            end
            slab(first)
        end
        c.stack = st
        table.insert(stacks, st)
        return true
    end

    -- What stands on it: each inside its own cell.
    local houses, trees, turn = 0, 0, nil
    local function plant(i)
        turn = turn or dice:next() % max(1, #stacks)
        local c = stacks[(i - 1 + turn) % #stacks + 1].cell
        if not c.fill then return end
        local wide, steep, middle = 1e9, 0, V(c.x, c.y, 0)
        for k = 1, c.n do
            local v, w = corners[c.corner[k]], corners[c.corner[if k < c.n then k + 1 else 1]]
            local a, b = line[v.at[TOP]], line[w.at[TOP]]
            wide = min(wide, near_segment(V(a.x, a.y, 0), V(b.x, b.y, 0), middle))
            steep = max(steep, abs(-a.z - c.top))
        end
        local room = high - c.top
        local function add(kind, sink, r, h)
            table.insert(g.props, { kind = kind, at = V(c.x, c.y, -c.top + sink), r = r, h = h, pick = dice:next() })
        end
        local most = if size == 1 then 7 elseif size == 2 then 5 elseif size == 3 then 3 else 2
        local x = dice:unit()
        if houses < most and steep < 1.3 and wide > 1.95 and room > 5 and x < 0.22 then
            local r = min(1.75, wide * 0.72)
            add("house", 0.15, r, r * 1.8)
            houses += 1
        elseif steep < 3.2 and wide > 1.2 and room > 3 and x < 0.72 and trees < 120 then
            local leafy = dice:unit() < 0.22
            local h = min(dice:within(3.8, 7.0) * (if leafy then 0.8 else 1), room - 0.4)
            add(if leafy then "leafy" else "pine", 0.2, min(h * (if leafy then 0.38 else 0.27), wide * 0.9), h)
            trees += 1
        elseif steep < 3 and wide > 1.2 and room > 1.5 and x < 0.86 then
            local boulder = dice:next() % 2 == 1
            add(if boulder then "boulder" else "bush", 0.1, min(1.2, wide * 0.6), dice:within(0.7, 1.4))
        end
    end

    -- Where the water comes down and goes over.
    local function lay_falls()
        local p = way_at(head)
        g.fall_foot = p
        local o = cell_at(p.x, p.y)
        if o and cells[o].bed then g.fall_foot = V(cells[o].x, cells[o].y, -bed_at(cells[o].s)) end
        g.fall_top = min(high, -g.fall_foot.z + 34)
        local at = edge - 7
        while at < edge + 7 do
            local w = way_at(at)
            local e = cell_at(w.x, w.y)
            if not e or not cells[e].bed then break end
            at += 0.25
        end
        local w = way_at(at)
        g.lip = V(w.x, w.y, -bed_at(at))
        local go = (way_at(at + 1)) - (way_at(at - 1))
        g.lip_out = unit(V(go.x, go.y, 0))
    end

    -- ---- one part after the other

    local stage, part = 1, 0
    local gone, most_gone = 0, 0                              -- of a stage, 0 to 1; and of it all
    local function each(count, budget, cheap, act)            -- so many of them at a time; those with little to do count for less
        local left = budget
        while part < count and left > 0 do
            part += 1
            left -= if act(part) == false then cheap else 1
        end
        gone = part / count
        if part < count then return false end
        part = 0
        return true
    end
    local slit_round = 0
    local STAGES = {
        function()
            walk()
            part += 1
            gone = part / WALKS
            if part < WALKS then return false end
            part = 0
            if best_q > -1e8 then return true end
            size += 1                                         -- a smaller one then
            if size > #SIZES then g.no_room = true end
            return false
        end,
        function() lay_way(); neck_s = head + 10; return true end,
        function()
            for _ = 1, 6 do
                if neck_s >= edge - 38 then return true end
                look_for_necks(neck_s)
                neck_s += STEP
            end
            return false
        end,
        function() lay_finds(); return true end,
        function() lay_banks(); return true end,
        function() return each(floor((x1 - x0) / (SPACE / 2)), 5, 1, function(i) lay_row(i - 1) end) end,
        function() return each(#cells, 24, 0.02, fill_cell) end,
        function()
            if not each(#cells, 20, 0.02, look_for_slit) then return false end
            slit_round += 1
            return not fill_slits() or slit_round >= 3
        end,
        function()
            local most = if size == 1 then 7 elseif size == 2 then 5 elseif size == 3 then 3 else 0
            return each(90, 8, 1, function(i) if rocks < most then one_more_rock(i - 1) end end)
        end,
        function() return each(#cells, 110, 0.05, raise_cell) end,
        function() return each(#corners, 600, 1, function(i) raise_corner(corners[i]) end) end,
        function() return each(#corners, 260, 1, line_corner) end,
        function() return each(#cells, 26, 0.02, build_cell) end,
        function() return each(#stacks, 200, 1, plant) end,
        function() lay_falls(); known = {}; return true end,
    }
    -- What a step of each takes, and all of them together: thousandths of a second on a fast computer, some ten times that on the goggles.
    local STEPS = { 1, 0.1, 0.5, 0.6, 1.9, 1.1, 1.1, 0.06, 0.05, 0.15, 0.25, 0.3, 1.7, 0.15, 0.2 }
    local ALL = { 43, 0.1, 6, 0.6, 1.9, 24, 39, 0.8, 0.6, 1.2, 0.9, 2, 22, 0.3, 0.2 }
    local sum = 0
    for _, t in ALL do sum += t end
    -- True: it is all there. g.no_room, g.no_height: there is no place for one. And what it took.
    function g:work()
        if g.ready then return true, 0 end
        if g.no_room or g.no_height then return false, 0 end
        local took = STEPS[stage]
        gone = 0
        if STAGES[stage]() then stage += 1; gone = 0 end
        g.ready = stage > #STAGES
        local done = if g.ready then 0 else ALL[stage] * gone
        for i = 1, stage - 1 do done += ALL[i] end
        most_gone = max(most_gone, done / sum)                -- (a smaller one begins anew: it does not go back)
        g.gone = most_gone
        return g.ready, took
    end
    function g:count() return { cells = #cells, corners = #corners, faces = faces, stacks = #stacks, props = #g.props, long = g.long, size = size, finds = #g.finds, narrows = #g.narrows } end

    -- ---- what is hit

    local function in_rock(x, y, z)
        local o = cell_at(x, y)
        local st = o and cells[o].stack
        if not st then return false end
        for _, b in st.slabs do
            if -z <= b.z1 and -z >= b.z0 then
                local inside = false                          -- so many of its faces over it: an odd number, and it is in it
                for i = b.first, b.last do
                    local p, q, r = fa[i], fb[i], fd[i]
                    local over = false
                    if (p.y > y) ~= (q.y > y) and x < p.x + (q.x - p.x) * (y - p.y) / (q.y - p.y) then over = not over end
                    if (q.y > y) ~= (r.y > y) and x < q.x + (r.x - q.x) * (y - q.y) / (r.y - q.y) then over = not over end
                    if (r.y > y) ~= (p.y > y) and x < r.x + (p.x - r.x) * (y - r.y) / (p.y - r.y) then over = not over end
                    if over then
                        local n = fn[i]
                        if abs(n.z) > 1e-9 and p.z - ((x - p.x) * n.x + (y - p.y) * n.y) / n.z < z then inside = not inside end
                    end
                end
                if inside then return true end
            end
        end
        return false
    end
    g.in_rock = in_rock
    -- By the GPS's margin all round.
    function g.deep_in_rock(p)
        if not in_rock(p.x, p.y, p.z) then return false end
        for i = 0, 7 do if not in_rock(p.x + cos(i * pi / 4) * TOUCH, p.y + sin(i * pi / 4) * TOUCH, p.z) then return false end end
        return in_rock(p.x, p.y, p.z - TOUCH) and in_rock(p.x, p.y, p.z + TOUCH)
    end
    -- How far to the nearest rock to a side; nothing when there is none near.
    function g.beside(p)
        for _, r in { 0, 1, CLOSER, 2.75, CLOSE } do
            for i = 0, 7 do if in_rock(p.x + cos(i * pi / 4) * r, p.y + sin(i * pi / 4) * r, p.z) then return r end end
        end
        return nil
    end
    -- No rock within m metres of the way from a to b, along the ground.
    function g.clear_of(a, b, m)
        a, b = V(a.x, a.y, 0), V(b.x, b.y, 0)
        for _, s in stacks do
            if #s.slabs > 0 and near_segment(a, b, V(s.x, s.y, 0)) < m + s.r then return false end
        end
        return true
    end
    -- The middle of it, how far it goes to each side.
    function g.extent()
        local a0, a1, b0, b1 = 1e9, -1e9, 1e9, -1e9
        for _, s in stacks do a0, a1, b0, b1 = min(a0, s.x - s.r), max(a1, s.x + s.r), min(b0, s.y - s.r), max(b1, s.y + s.r) end
        return V((a0 + a1) / 2, (b0 + b1) / 2, 0), hypot(a1 - a0, b1 - b0) / 2
    end
    return g
end

return gorge
