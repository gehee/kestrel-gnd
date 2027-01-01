-- The island as a thing in the world: a place for it is looked for ahead of the pilot, it is made a little in each picture
-- (rock.luau), comes up, is lit - and what the pilot flies through and into is told to the game (island.luau).
local u = require("util")
local rock = require("rock")
local ground = require("ground")
local skin = require("skin")
local wave = require("wave")
local props = require("props")
local water = require("water")
local shapes = require("shapes")
local V = vector.create
local dot, cross, norm = vector.dot, vector.cross, vector.magnitude
local max, min, abs, sin, cos, huge, pi = math.max, math.min, math.abs, math.sin, math.cos, math.huge, math.pi
local UP, SIDES, lerp = u.UP, rock.SIDES, u.lerp

local isle = {}
local MARGIN = 1.5                             -- past an opening's edge: the GPS is not exact
local CLEAR = 10                               -- none comes up nearer to the quad than this, nor to where it is in a second
local HOME = 30                                -- its nearest side from the take-off
local LOW, LEAST_HIGH = 1.0, 16                -- its lowest point over the least the field asks for; and what it needs of height
local WORK, FILL = 5, 2600                     -- made in one picture; faces that go to the goggles in one
local LOOK = 2                                 -- no room: looked for again after so many seconds
local SAME = 3                                 -- the same tunnel again sooner than this, and it is not the lit one: not told

local arrow, halo = assets.model("assets/arrow.glb"), assets.model("assets/halo.glb")
local ARROW, HALO = max(arrow.length, arrow.width, arrow.height), max(halo.length, halo.width, halo.height)
-- Given new corners in every picture: the stones round the mouths and the ribs in the lit tunnel; and lines of light.
local bands = assets.mesh({ V(0, 0, 0), V(0.01, 0, 0), V(0, 0.01, 0) }, { 1, 2, 3 }, { unlit = true })
local outline = assets.mesh({ V(0, 0, 0), V(0.01, 0, 0), V(0, 0.01, 0) }, { 1, 2, 3 }, { unlit = true })
local inline = assets.mesh({ V(0, 0, 0), V(0.01, 0, 0), V(0, 0.01, 0) }, { 1, 2, 3 }, { unlit = true })

-- Flat pieces in their colours, for a shape.
local function pieces()
    local corners, colours, n = {}, {}, 0
    local p = {}
    function p.quad(a, b, c, d, colour)
        for _, v in { a, b, c, a, c, d } do n += 1; corners[n], colours[n] = u.out(v), colour end
    end
    -- A line: width metres wide, but no thinner than so many thousandths of its distance; turned to the eye, and a little before what it is on.
    function p.line(eye, a, b, width, least, colour)
        local side = cross(b - a, eye - a)
        local l = norm(side)
        if l < 1e-6 then return end
        side /= l
        local da, db = norm(a - eye), norm(b - eye)
        local wa, wb = side * (0.5 * max(width, least * da)), side * (0.5 * max(width, least * db))
        a, b = a + (eye - a) * (0.004 + 0.03 / max(1, da)), b + (eye - b) * (0.004 + 0.03 / max(1, db))
        p.quad(a - wa, a + wa, b + wb, b - wb, colour)
    end
    function p.give(shape)                     -- false: there is nothing
        if n == 0 then return false end
        local faces = table.create(n, 0)
        for i = 1, n do faces[i] = i end
        shape:change(corners, faces, { colors = colours })
        return true
    end
    return p
end

local last_at = nil                            -- where the last one hung: the next goes somewhere else
local flown = {}                               -- squares of the ground that were flown over: there is nothing in the way there

function isle.new(tell)
    local r = { state = "looking" }
    local g, w, faces, trees = nil, nil, nil, nil
    local at, size, half, high = nil, 0, 0, 0
    local look_at, gone = -huge, false
    local lit, lit_end, run, run_end, last_run = nil, 1, nil, 1, nil
    local last, last_t, last_told, told_at = nil, 0, nil, -huge
    local stuck, hit_at, hit_p, pull_at = false, -huge, V(0, 0, 0), -huge
    local neon, shared = false, false
    local quad = V(0, 0, 0)
    local fall, smoke = nil, nil
    local aim, middle, pointer, ring_light, band, out_lines, in_lines, labels = nil, nil, nil, nil, nil, nil, nil, nil
    local picture = 0
    local settled = false                      -- the front is past it all

    local function by_quad(c, m)
        local v = u.back(drone.vel)
        return u.near_segment(quad, quad + V(v.x, v.y, 0), V(c.x, c.y, quad.z)) < m + CLEAR
    end

    -- ---- where: as large a one as there is room for

    local function find_place()
        local f = ground.now()
        local least = f.low + LOW
        if f.top - least < LEAST_HIGH then r.state = "low"; return end
        local v = u.back(drone.vel)
        local ahead = if u.hypot(v.x, v.y) > 2 then math.atan2(v.y, v.x) else (function() local d = u.back(drone.forward); return math.atan2(d.y, d.x) end)()
        local crowded = false
        for k, z in rock.SIZES do
            local reach = z[1] + rock.REACH
            local best, low = -1e9, 0
            local function floor_at(c)         -- over the highest ground under it, as far as that is known
                local rise = f.rise(c.x, c.y)
                for i = 0, 7 do rise = max(rise, f.rise(c.x + cos(i * pi / 4) * reach, c.y + sin(i * pi / 4) * reach)) end
                return least + rise
            end
            local function better(c, q)
                if q <= best then return end
                local lowest = floor_at(c)
                if f.top - lowest < z[2] then return end
                if by_quad(c, reach) then crowded = true else best, at, low = q, c, lowest end      -- (rather that than a smaller one)
            end
            local function known(c) return flown[(c.x // 10) * 10000 + c.y // 10] end
            local function off_way(c)
                local d = math.atan2(c.y - quad.y, c.x - quad.x) - ahead
                return abs(d - 2 * pi * u.round(d / (2 * pi)))
            end
            local tried = 0
            for i = 1, if f.bounded then 500 else 60 do
                if f.bounded then
                    if tried >= 60 then break end
                    local c = V(rng.range(f.x0, f.x1), rng.range(f.y0, f.y1), 0)
                    if f.edge(c.x, c.y) >= reach and norm(c - f.home) >= HOME + reach then
                        tried += 1
                        local d, inside = u.hypot(c.x - quad.x, c.y - quad.y), true
                        for n = 1, 8 do
                            local p = lerp(quad, c, n / 8)
                            inside = inside and f.edge(p.x, p.y) > -2
                        end
                        better(c, (if known(c) then 1 else 0) + (if inside then 1.5 else 0) + rng.unit() - off_way(c) - max(0, 35 + reach - d) / 15 - max(0, d - 65 - reach) / 30
                            - (if last_at and u.hypot(c.x - last_at.x, c.y - last_at.y) < 15 then 3 else 0))
                    end
                else
                    local off = rng.range(-1, 1) * (if i <= 30 then pi / 3 else pi)
                    local c = quad + u.along(ahead + off) * rng.range(30 + reach, 70 + reach)
                    c = V(c.x, c.y, 0)
                    if f.edge(c.x, c.y) >= reach + 2 and norm(c - f.home) >= HOME + reach then better(c, (if known(c) then 3 else 0) - abs(off) + rng.unit()) end
                end
            end
            if best > -1e8 then
                size, half, high = k, reach, z[2]
                at = V(at.x, at.y, -(low + high))
                last_at = at
                neon = settings.art_style == 0
                g = rock.new(size, u.dice(rng.int(1, 2147483647)), f.top + at.z, half, neon)
                faces, shared = skin.new(shapes.rock), false
                r.state, r.no_room = "looking", false
                return
            end
            if crowded then break end
        end
        r.state = if crowded then "crowded" else "looking"
        r.no_room = f.bounded and not crowded
    end

    local function come_up()
        w = wave.new(at, half, -(-at.z - high), at.z)
        faces.cover = if neon then 0.90 else 1
        faces:put(true)
        trees = props.new(g.props)
        trees:put()
        if g.fall then fall = water.fall({ top = g.fall.top, long = g.fall.long, down = g.fall.down, out = g.fall.out, wide = g.fall.wide, into = 0.01, away = 5 }) end
        local chimneys = {}
        local n = 0
        for _, o in g.props do
            if o.kind == "house" then
                n += 1
                if n % 2 == 1 then table.insert(chimneys, trees.chimney(o)) end
            end
        end
        smoke = water.smoke(chimneys)
        r.state = "up"
        tell.placed()
    end

    -- Another entrance: not of the tunnel just flown, and rather one that is seen from here. The shaft is flown down.
    function r.light()
        local pick, ending, best = nil, 1, -1e9
        for i, t in g.tunnels do
            if #g.tunnels > 1 and i == lit then continue end
            for e = 1, if t.kind == "shaft" then 1 else 2 do
                local q = rng.unit() * (if lit then 1.6 else 0.3) + (if t.kind == "shaft" and lit then 0.5 else dot(u.unit(quad - g.mouth(t, e)), t.out[e])) - (if i == last_run then 1 else 0)
                if q > best then best, pick, ending = q, i, e end
            end
        end
        lit, lit_end = pick, ending
    end
    function r.label(text) labels = text end

    -- What of it is made in one picture (as river.luau does it). True: it is all there.
    local function work()
        local left = WORK
        while left > 0 and not g.ready do
            local _, took = g:work(faces, at)
            left -= took
        end
        if not g.ready then r.gone = 0.8 * g.gone; return false end
        while left > 0 and not shared do shared = faces:share(); left -= 0.2 end
        if not shared or left < WORK * 0.6 then r.gone = 0.85; return false end
        local all = faces:fill(FILL)
        r.gone = 0.85 + 0.15 * faces.part
        return all
    end
    function r.part() return r.gone end        -- how much of it is made, 0 to 1; nil: there is no place for it yet

    -- ---- the picture

    local function see()
        local eye, t = quad, time.now
        local next_, after = hud.colors.next, hud.colors.after
        picture += 1
        faces:show(w.state ~= "waiting")
        if w.state == "over" and not settled then
            settled = true
            faces:over()
            for _, l in { band, out_lines, in_lines } do l.rises = false end
        end
        -- (what moves by itself has a new place in every third picture: the things on it and the water in one, the light in the next)
        local water_now, light_now = picture % 3 == 0, picture % 3 == 1
        if water_now then trees:step(eye, w) end
        faces:light(eye, max(0, 1 - (t - hit_at) / 0.8), hit_p)
        if fall and water_now then fall:step(eye, w:seen(g.fall.top)) end
        if picture % 3 == 2 then smoke:step(eye, w) end
        local inside = g.tunnel_at(eye, MARGIN)
        local deep = not inside and g.within(eye)              -- (in the stone: it is not in the way of the way out)
        if deep ~= (r.deep or false) then r.deep = deep; faces:alpha(if deep then 0.3 else faces.cover) end

        -- The mouths, and the ribs through the lit tunnel, the way it is to be flown: bright ones run on.
        if light_now then
        local p = pieces()
        for i, o in g.tunnels do
            for e = 1, 2 do
                local m = g.mouth(o, e)
                if w:seen(m) < 0.01 then continue end
                local strong = if run then i == run and e ~= run_end else i == lit and e == lit_end
                local exit = not run and i == lit and e ~= lit_end
                local beat = if strong then 0.92 + 0.08 * sin(t * 6) else 1
                local c = if strong then next_ * beat elseif exit then after else u.CUT
                local ring, rim = g.ring(o, e), o.rim[e]
                if neon then
                    if not strong and not exit then c = hud.colors.quiet end
                    c *= if strong then 0.85 + 0.15 * sin(t * 6) elseif exit then 0.9 else 0.55
                    local face = lerp(V(0.05, 0.075, 0.10), next_, if strong then 0.22 else 0)
                    for k = 1, SIDES do
                        local o2 = k % SIDES + 1
                        p.quad(ring[k], ring[o2], rim[o2], rim[k], face)
                        p.line(eye, ring[k], ring[o2], if strong then 0.2 else 0.09, if strong then 0.004 else 0.002, c)
                        p.line(eye, rim[k], rim[o2], if strong then 0.07 else 0.04, 0.0014, c * 0.8)
                    end
                else
                    local plain = not strong and not exit
                    if plain then c = u.shade(c, o.out[e]); c = lerp(c, u.HAZE, u.haze(norm(m - eye))) end
                    for k = 1, SIDES do            -- cut like stones: lighter and darker by turns
                        local o2 = k % SIDES + 1
                        local s = (if plain then 0.14 else 0.20) * ((k - 1) * 3 % 4 - 1.5) / 1.5
                        local tone = if s > 0 then lerp(c, V(1, 1, 1), s) else c * (1 + s)
                        local lip = if plain then 0.97 else 0.92
                        p.quad(m + (ring[k] - m) * lip, m + (ring[o2] - m) * lip, rim[o2], rim[k], tone)
                    end
                end
            end
            if (i == run or (not run and i == lit)) and w:seen(o.at[1]) >= 1 then
                local from = if i == run then run_end else lit_end
                for k = 3, #o.at - 1, 2 do
                    local along = if from == 2 then #o.at - k else k - 1
                    local light = 0.5 + 0.5 * max(0, 1 - ((t * 1.6 - along * 0.16 + 100) % 1) * 2.5)
                    local c = o.at[k]
                    for s = 1, SIDES do
                        local s2 = s % SIDES + 1
                        local a, b = o.wall[k][s] - c, o.wall[k][s2] - c
                        if neon then p.line(eye, c + a * 0.96, c + b * 0.96, 0.08, 0.002, next_ * light)
                        else p.quad(c + a * 0.99, c + b * 0.99, c + b * 0.92, c + a * 0.92, next_ * (1 - (0.55 - 0.5 * light + 0.08 * ((s - 1) * 3 % 4)))) end
                    end
                end
            end
        end
        if not band then band = scene.add(bands, { place = { at = V(0, 0, 0) }, alpha = 0, rises = not settled }) end
        band.alpha = if p.give(bands) then 1 else 0
        end

        -- Its edges in light: those of its outline as it is seen from here strong, the others that face here faint.
        if neon and picture % 3 == 2 then
            local strong, faint = pieces(), pieces()
            local c1, c2 = if deep then u.WARN else after, lerp(hud.colors.quiet, after, 0.4)
            for _, e in g.edges do
                local to = eye - e.a
                local s1, s2 = dot(to, e.n1) > 0, dot(to, e.n2) > 0
                if (s1 or s2 or deep) and (w:seen(e.a) > 0.01 or w:seen(e.b) > 0.01) then
                    if s1 ~= s2 or deep then strong.line(eye, e.a, e.b, 0.07, 0.0016, c1)
                    else faint.line(eye, e.a, e.b, 0.035, 0.0010, c2) end
                end
            end
            if not out_lines then
                out_lines = scene.add(outline, { place = { at = V(0, 0, 0) }, alpha = 0, rises = not settled })
                in_lines = scene.add(inline, { place = { at = V(0, 0, 0) }, alpha = 0, rises = not settled })
            end
            out_lines.alpha = if strong.give(outline) then 0.8 else 0
            in_lines.alpha = if faint.give(inline) then 0.32 else 0
        end

        -- A little light round the one to fly to, and an arrow over the lit entrance, down at it.
        local which, ending = run or lit, if run then 3 - run_end else lit_end
        if not pointer then
            ring_light = scene.add(halo, { place = { at = V(0, 0, 0) }, alpha = 0 })
            pointer = scene.add(arrow, { place = { at = V(0, 0, 0) }, alpha = 0, faces_you = true })
        end
        local shown = which and w:seen(g.mouth(g.tunnels[which], ending)) or 0
        if shown >= 0.6 then
            local o = g.tunnels[which]
            local m, out, face = g.mouth(o, ending), o.out[ending], o.face[ending]
            ring_light.pos = u.out(m - out * 0.06)
            ring_light.facing, ring_light.pitch = math.deg(math.atan2(face.y, face.x)), math.deg(math.asin(u.clamp(-out.z, -1, 1)))
            ring_light.size = (o.r / cos(pi / 8) + rock.COLLAR) * HALO * (1 + 0.02 * sin(t * 6))
            ring_light.tint = next_
            ring_light.alpha = 0.5 + 0.08 * sin(t * 6)
            local level = u.hypot(out.x, out.y)        -- 0: it opens upwards
            local tip = m + out * 0.6 + UP * (0.6 + (o.r + rock.COLLAR) * level)
            local d = norm(tip - eye)
            local s = u.clamp(d * 0.05, 2.4, 7)
            pointer.pos = u.out(tip + UP * (0.18 * s * (1 + sin(t * 5))))
            pointer.size = s * ARROW
            pointer.tint = next_
            pointer.alpha = if run then 0 else 0.95 * u.clamp((d - 6) / 6, 0, 1)
            shapes.words(pointer, if not run and w.state == "over" and d > 8 then labels else nil, next_)
        else
            ring_light.alpha, pointer.alpha = 0, 0
            shapes.words(pointer, nil, next_)
        end
        -- Where to: the lit mouth, or on through to the other end of the one flown in; on the map its middle too.
        if which and w.state ~= "waiting" then
            local p2 = u.out(g.mouth(g.tunnels[which], ending))
            if not aim then
                aim = scene.add(shapes.nothing, { place = { at = p2 }, alpha = 0, target = true })
                middle = scene.add(shapes.nothing, { place = { at = u.out(w.c) }, alpha = 0, target = "dot" })
            end
            aim.pos = p2
            aim.target = if w.state == "over" then true else "dot"
        end
    end

    -- ---- what the way flown goes into and through: from a to b

    local function fly(a, b, t0, t)
        local d = b - a
        local len = norm(d)
        if u.hypot(b.x - at.x, b.y - at.y) < half + len + 2 and abs(b.z - w.c.z) < high / 2 + len + 8 then
            local function clear(p)
                if g.tunnel_at(p, MARGIN) then return true end
                for _, o in g.tunnels do
                    for e = 1, 2 do
                        local m = g.mouth(o, e)
                        if u.near_segment(m, m + o.out[e] * 6, p) < o.r + MARGIN then return true end
                    end
                end
                return false
            end
            local n, stone = u.clamp(math.ceil(len / 0.5), 1, 24), false
            for i = 1, n do
                local p = a + d * (i / n)
                if g.within(p) and not clear(p) then
                    stone = true
                    if not stuck then
                        hit_at, hit_p, run = t, p, nil
                        tell.hit()
                    end
                    break
                end
            end
            stuck = stone
        else
            stuck = false
        end
        -- In at a mouth, and out at one.
        if not stuck then
            for i, o in g.tunnels do
                for e = 1, 2 do
                    local k = u.through(g.mouth(o, e), o.out[e], o.r + MARGIN, a, b)
                    if not k then continue end
                    if dot(d, o.out[e]) < 0 then run, run_end = i, e; continue end
                    local whole = run == i and run_end ~= e      -- (else turned round in it)
                    run = nil
                    if whole then
                        local was_lit, when = i == lit and e ~= lit_end, t0 + (t - t0) * k
                        local same = not was_lit and i == last_told and when - told_at < SAME
                        last_run, last_told, told_at = i, i, when
                        if not same then
                            hud.streaks(1)
                            tell.pass({ where = o.kind, lit = was_lit, at = when })
                        end
                    end
                end
            end
        end
        -- Down the shaft so fast that the bend out of it is missed (0.3 s to start, then 2 g).
        if run and g.tunnels[run].kind == "shaft" and run_end == 1 then
            local sink, left = -drone.vel.z, g.mouth(g.tunnels[run], 2).z - b.z
            if sink > 6 and left < sink * 0.3 + sink * sink / (4 * 9.81) then pull_at = t end
        end
    end

    -- In every picture.
    function r.step()
        if field.indoor then r.state = "indoors"; return end
        local t = time.now
        quad = u.back(drone.pos)
        local a, t0 = if last and t - last_t <= 0.3 then last else quad, last_t
        last, last_t = quad, t
        flown[(quad.x // 10) * 10000 + quad.y // 10] = true
        if not w then
            if g and by_quad(at, half) then g, r.gone = nil, nil end          -- (never round the quad, nor right before it: another place)
            if not g then
                if field.far or t < look_at then return end
                find_place()
                if not g then look_at = t + LOOK end
                return
            end
            if not work() then return end
            come_up()
        end
        w:step(quad)
        see()
        if w:there(quad) then fly(a, quad, t0, t) else stuck, run = true, nil end
        r.lit = if lit then g.tunnels[lit].kind else nil
        r.flying = if not run then nil elseif run == lit and run_end == lit_end then "lit" else "other"
        r.pull_out = t - pull_at < 0.4
        r.tunnels = #g.tunnels
    end
    function r.words() return if w then w:words() else nil end
    return r
end

return isle
