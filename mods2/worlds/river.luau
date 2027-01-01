-- The canyon as a thing in the world: it is laid out a part in each picture (gorge.luau), comes up, is lit, its river
-- runs - and what the pilot flies into, by and through is told to the game (canyon.luau). It is kept from one flight to
-- the next, as long as the same one is asked for and the take-off is where it was.
local u = require("util")
local gorge = require("gorge")
local ground = require("ground")
local skin = require("skin")
local wave = require("wave")
local props = require("props")
local water = require("water")
local shapes = require("shapes")
local V = vector.create
local dot, norm = vector.dot, vector.magnitude
local max, min, abs, sin, huge = math.max, math.min, math.abs, math.sin, math.huge
local UP = u.UP

local river = {}
local MARGIN = 1.5                                -- past an opening's edge: the GPS is not exact
local CLEAR = 8                                   -- it does not come up with rock nearer to the quad than this
local OVER = 17                                   -- higher over the river than this is not in the gorge
local OUT = 5                                     -- seconds out of the gorge: the run is over
local LOOK = 2                                    -- no room: looked for again after so long

local gem, glow = assets.model("assets/gem.glb"), assets.model("assets/glow.glb")
local GEM, GLOW = max(gem.length, gem.width, gem.height), max(glow.length, glow.width, glow.height)

local kept = nil                                  -- { g, rock, wet, props }: what was made last. fresh: no flight has been in it yet
local prepare_at = -huge
local FILL = 2600                                 -- faces that go to the goggles in one picture

-- What it is laid out for, and whether that is still so: a play area made or read since, a lower ceiling, a shorter
-- Distance - what stands is never one for a larger field.
local function field_now() return { area = not field.indoor and field.area or nil, top = field.top, low = field.floor, radius = field.radius } end
local function fits(f)
    local n = field_now()
    if (n.area == nil) ~= (f.area == nil) or abs(n.top - f.top) > 0.5 or abs(n.low - f.low) > 0.5 then return false end
    if not n.area then return abs(n.radius - f.radius) <= 0.5 end
    if #n.area ~= #f.area then return false end
    for i, p in n.area do if u.hypot(p.x - f.area[i].x, p.y - f.area[i].y) > 1 then return false end end
    return true
end

local function begin(number, stands)
    local land = ground.now(gorge.HOME_OFF, 150, stands)
    kept = { g = gorge.new(number, land), rock = skin.new(shapes.rock), wet = skin.new(shapes.wet), at = 0, part = 0, field = field_now() }
end

-- What of it is made in one picture: the goggles show the video and the picture before meanwhile. True: it is all there.
local WORK = 5                                    -- (as gorge.luau counts it: a twentieth of a second on the goggles)
local function work()
    local k = kept
    local g, left = k.g, WORK
    if k.ready then                               -- (its shapes may have been another world's since)
        return k.wet:fill(FILL) and k.rock:fill(FILL)
    end
    while left > 0 do
        local done, took = g:work()
        left -= took
        if done then break end
        if g.no_room or g.no_height or left <= 0 then k.part = 0.86 * (g.gone or 0); return false end
    end
    -- Its faces, shared out.
    local f = g.face
    while k.at < #f.a and left > 0 do
        for i = k.at + 1, min(#f.a, k.at + 900) do
            k.at = i
            local c, side = f.c[i], f.side_of[i]
            if side then                          -- (its streaks: how far down the river, how far off its middle, and how it runs)
                local fast = f.wet[i]
                c = vector.min(c * 1.15, V(1, 1, 1))
                k.wet:add(f.a[i], f.b[i], f.d[i], c, c, c, V(f.k1[i], side.x, fast), V(f.k2[i], side.y, fast), V(f.k3[i], side.z, fast))
            else
                k.rock:add(f.a[i], f.b[i], f.d[i], vector.min(c * f.k1[i], V(1, 1, 1)), vector.min(c * f.k2[i], V(1, 1, 1)), vector.min(c * f.k3[i], V(1, 1, 1)))
            end
        end
        left -= 0.12
    end
    if k.at < #f.a then k.part = 0.87; return false end
    while left > 0 and not k.shared do
        k.shared = k.wet:share() and k.rock:share()
        left -= 0.2
    end
    if not k.shared then k.part = 0.87 + 0.07 * min(1, #k.rock.tiles / #shapes.rock); return false end
    if left < WORK * 0.6 then return false end    -- (in a picture of their own)
    if not k.wet:fill(FILL) or not k.rock:fill(FILL) then k.part = 0.94 + 0.06 * (k.rock.part or 0); return false end
    k.props = props.new(g.props)
    k.ready, k.part = true, 1
    return true
end

-- On the ground, before a flight: the next one is laid out already, if the goggles know where the quad stands. number: as below.
function river.prepare(number)
    if field.indoor then return end
    local at = u.back(drone.pos)
    if kept and ((number > 0 and kept.g.number ~= number) or (number == 0 and not kept.fresh) or kept.g.no_room or kept.g.no_height or not fits(kept.field)
        or u.hypot(kept.g.home.x - at.x, kept.g.home.y - at.y) > gorge.HOME_OFF) then kept = nil end
    if not kept then
        if time.now < prepare_at then return end
        prepare_at = time.now + LOOK
        begin(if number > 0 then number else rng.int(1, gorge.MOST_NUMBER), true)
        kept.fresh = true
    end
    if not kept.ready then work() end
end

-- tell: the game's answers to what happens. number: which one; 0: another by chance; same: the one there is stays.
function river.new(number, tell, words, same)
    local r = { state = "making", number = 0, finds = 0, found = 0, running = false, run_time = 0, done = 0, away = 0 }
    local g, w = nil, nil
    local look_at = -huge
    local found, marks = {}, {}
    local fall, lip, aim, run_sign, next_find = nil, nil, nil, nil, nil
    local last, last_t = nil, 0
    local stuck, hit_at, hit_p, near_at, near_m = false, -huge, V(0, 0, 0), -huge, nil
    local in_narrow, narrow_from, narrow_since = nil, 0, 0
    local run_from, out_at, through_t = 0, time.now, 0

    if kept and fits(kept.field) and (kept.g.number == number or (number == 0 and (same or kept.fresh))) then number = kept.g.number; kept.fresh = false else kept = nil end
    if number == 0 then number = rng.int(1, gorge.MOST_NUMBER) end
    r.number = number

    -- ---- it is made, a part in each picture. True: it is all there

    local function make()
        if not kept then
            if time.now < look_at then return false end
            begin(number, false)
        end
        g = kept.g
        r.finds = #g.finds
        if g.no_height then r.state = "low"; look_at = time.now + LOOK; kept = nil; return false end
        r.state, r.no_room = "making", false
        if work() then return true end
        if g.no_room then r.no_room = true; look_at = time.now + LOOK; kept = nil end
        return false
    end
    function r.part() return if kept then kept.part else 0 end    -- how much of it is made, 0 to 1

    local function gems()
        for i, f in g.finds do
            marks[i] = {
                glow = scene.add(glow, { place = { at = V(0, 0, 0) }, alpha = 0, faces_you = true, tint = hud.colors.next }),
                gem = scene.add(gem, { place = { at = V(0, 0, 0) }, alpha = 0, tint = hud.colors.next, label_tint = hud.colors.next }),
            }
        end
    end
    local function come_up(b)
        local c, reach = g.extent()
        w = wave.new(c, reach, -g.low, -g.high)
        kept.rock:put(true)
        kept.wet:put()
        kept.props:put()
        gems()
        local high = g.fall_top + g.fall_foot.z
        fall = water.fall({ top = g.fall_foot + UP * high, long = high, wide = 1.75, into = high * 0.45, away = 0.01, spray = true })
        lip = water.fall({ top = g.lip, long = 8, wide = g.river, out = g.lip_out, into = 0.01, away = 6 })
        out_at = time.now
        r.state, r.finds = "up", #g.finds
        tell.placed()
    end
    function r.remove()
        scene.clear()
        r.gone = true
    end

    -- ---- the picture

    local turn = false                                    -- every second picture
    local settled = false                                 -- the front is past it all

    local function see(b)
        local eye = b
        local t = time.now
        local accent = hud.colors.next
        kept.rock:show(w.state ~= "waiting")
        kept.wet:show(w.state ~= "waiting")
        if w.state == "over" and not settled then settled = true; kept.rock:over(); kept.wet:over() end
        kept.props:step(eye, w)
        local hot = max(0, 1 - (t - hit_at) / 0.8)
        kept.rock:light(eye, hot, hit_p)
        kept.wet:light(eye, hot, hit_p)
        local a, c = 4.85 * t / 9 % 1, 8.4 * t / 9 % 1
        kept.wet:run(eye, 4.5, 9, a, c)
        -- (in the rock: it is not in the way of the way out)
        local deep = g.in_rock(eye.x, eye.y, eye.z)
        if deep ~= (r.deep or false) then
            r.deep = deep
            kept.rock:alpha(if deep then 0.4 else 1, eye, if deep then 25 else huge)
        end
        turn = not turn                                   -- (one in one picture, the other in the next)
        if turn then fall:step(eye, w:seen(g.fall_foot)) else lip:step(eye, w:seen(g.lip)) end
        local quiet = w.state == "over" and not r.running
        for i, f in g.finds do
            local m = marks[i]
            local at = V(f.at.x, f.at.y, -(f.roof - 2 + 0.15 * sin(t * 2)))
            local d = norm(at - eye)
            local near = if found[i] or w:seen(at) < 1 then 0 else u.clamp((d - 2) / 3, 0, 1)
            m.gem.alpha, m.glow.alpha = near, 0.55 * near
            if near > 0 then
                local size = max(0.55, 0.0073 * d)
                m.gem.pos, m.glow.pos = u.out(at), u.out(at + u.unit(at - eye) * (1.2 * size))
                m.gem.size, m.glow.size = size * GEM, size * 2.6 * GLOW
                m.gem.facing = math.deg(t * 1.2) % 360
                m.gem.tint, m.glow.tint = accent, accent
            end
            shapes.words(m.gem, if quiet and near > 0 and d > 10 and d < 48 then words[f.kind] else nil, accent)
        end
        if not run_sign then run_sign = scene.add(shapes.nothing, { place = { at = u.out(g.fall_foot + UP * 13) }, alpha = 0 }) end
        local d = norm(g.fall_foot + UP * 13 - eye)
        shapes.words(run_sign, if quiet and d > 14 and d < 170 then words.run else nil, hud.colors.text)
    end

    -- Where to: the falling water, or on a run the river itself; and the nearest that was not found yet, on the map.
    local function lead(b)
        if w.state == "waiting" then return end
        local at = if r.running then (g.along_way(b.x, b.y)) else 0
        local p = (g.way_at(if r.running then min(g.edge + 6, at + 14) else g.head)) + UP * 5
        local lost = r.running and time.now - out_at > 1
        if not aim then aim = scene.add(shapes.nothing, { place = { at = u.out(p) }, alpha = 0, target = true }) end
        aim.pos = u.out(p)
        aim.target = if w.state == "over" and (not r.running or lost) then true else "dot"
        local best = nil
        for i, f in g.finds do if not found[i] and (not best or norm(f.at - b) < norm(best.at - b)) then best = f end end
        if best then
            if not next_find then next_find = scene.add(shapes.nothing, { place = { at = u.out(best.at) }, alpha = 0, target = "dot" }) end
            next_find.pos = u.out(best.at)
        elseif next_find then
            next_find:remove()
            next_find = nil
        end
    end

    -- ---- what the way flown goes into, by and through: from a to b

    local function fly(a, b, t0, t)
        local d = b - a
        local len = norm(d)
        local n = u.clamp(math.ceil(len / 0.5), 1, 24)
        local stone = false
        for i = 1, n do
            local p = a + d * (i / n)
            if g.deep_in_rock(p) then
                stone = true
                if not stuck then
                    hit_at, hit_p, near_m = t, p, nil
                    tell.hit()
                end
                break
            end
        end
        stuck = stone
        local at, off = g.along_way(b.x, b.y)
        local half, over = g.half_at(at), -b.z - g.bed_at(at)
        -- Close by: said once it is behind and was not touched. (In the narrows it always is.)
        if turn and not stuck and t - hit_at > 1 and drone.speed > 5 and not (abs(off) < half + 1 and over < OVER and half < g.width / 2 - 1) then
            local m = g.beside(b)
            if m then near_m, near_at = min(near_m or huge, m), t end
        end
        if near_m and t - near_at > 0.35 then
            if near_m >= 1 then tell.close(near_m) end
            near_m = nil
        end
        -- Under and through.
        for i, f in g.finds do
            local k = u.through(f.at, f.way, 60, a, b)
            if k then
                local o = a + d * k - f.at
                local aside, h = abs(o.y * f.way.x - o.x * f.way.y), -(a.z + d.z * k)
                if aside <= f.wide + MARGIN and h >= f.floor - MARGIN and h <= f.roof + 3.5 + MARGIN and not stuck then
                    local first = not found[i]
                    if first then found[i] = true; r.found += 1 end
                    hud.streaks(1)
                    tell.pass({ where = f.kind, first = first })
                end
            end
        end
        -- The narrows: from one end to the other.
        if abs(off) < half + 2 and over > -2 and over < OVER then
            local now = nil
            for i, o in g.narrows do if at >= o.s0 and at <= o.s1 then now = i end end
            if now and now ~= in_narrow then
                local o = g.narrows[now]
                in_narrow, narrow_since = now, t
                narrow_from = if at - o.s0 < 6 then 1 elseif o.s1 - at < 6 then -1 else 0      -- (in over the wall: not the whole of it)
            elseif not now and in_narrow then
                local o = g.narrows[in_narrow]
                in_narrow = nil
                if (narrow_from > 0 and at > o.s1 and at < o.s1 + 12) or (narrow_from < 0 and at < o.s0 and at > o.s0 - 12) then
                    tell.pass({ where = "narrows", first = false, since = narrow_since })
                end
            end
        else
            in_narrow = nil
        end
        -- A run: in at the falling water, down the river, out over the edge.
        local function across(s)
            local p, wide = g.way_at(s)
            local go = (g.way_at(s + 2)) - (g.way_at(s - 2))
            go = u.unit(V(go.x, go.y, 0))
            if dot(d, go) <= 0 or -b.z <= -p.z - 2 or -b.z >= -p.z + 16 then return nil end
            return u.through(V(p.x, p.y, b.z), go, wide + MARGIN, a, b)
        end
        local k = across(g.head)
        if k then
            r.running, r.done, run_from, out_at = true, 0, t0 + (t - t0) * k, t
            hud.streaks(1)
            tell.run_start()
        elseif r.running and r.done > 0.45 then   -- (some of it may be cut off by a tunnel, most of it not)
            k = across(g.edge)
            if k then
                r.running = false
                hud.streaks(1)
                tell.run_end(t0 + (t - t0) * k - run_from)
            end
        end
        if r.running then
            local inside = abs(off) < half + 5 and over < OVER
            for _, f in g.finds do
                inside = inside or (f.kind == "tunnel" and u.near_segment(V(f.a.x, f.a.y, 0), V(f.b.x, f.b.y, 0), V(b.x, b.y, 0)) < gorge.CUT + 4)
            end
            if inside then
                out_at = t
                if abs(off) < half then r.done = u.clamp(max(r.done, (at - g.head) / (g.edge - g.head)), 0, 1) end
            elseif t - out_at > OUT then
                r.running = false
                tell.run_lost()
            end
        end
        r.run_time = if r.running then max(0, t - run_from) else 0
        r.away = if r.running then t - out_at else 0
    end

    -- In every picture.
    function r.step()
        if field.indoor then r.state = "indoors"; return end
        local b, t = u.back(drone.pos), time.now
        local a, t0 = if last and t - last_t <= 0.3 then last else b, last_t
        last, last_t = b, t
        if not w then
            if kept and (not fits(kept.field) or u.hypot(kept.g.home.x - field.home.y, kept.g.home.y - field.home.x) > gorge.HOME_OFF) then kept = nil end   -- (taken off somewhere else)
            if not make() then return end
            local v = u.back(drone.vel)
            if not g.clear_of(b, b + V(v.x, v.y, 0), CLEAR) then r.state = "crowded"; return end
            come_up(b)
        end
        w:step(b)
        see(b)
        if turn then lead(b) end
        if w:there(b) then fly(a, b, t0, t) else        -- (it is still coming up here; and round a quad that is there is no hit)
            stuck, near_m, in_narrow, out_at = true, nil, nil, t
        end
    end
    function r.words() return if w then w:words() else nil end
    -- It stands, and the field is another one now: it is to go.
    function r.misfit() return w ~= nil and not r.gone and not (kept and fits(kept.field)) end
    return r
end

return river
