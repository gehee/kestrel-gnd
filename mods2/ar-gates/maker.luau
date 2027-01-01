-- Makes a course: which elements it has, and where each goes so that a quad can fly from one to the next, all the way
-- round and over the line again. From the same number, level and field it is always the same one.
--
-- Its elements are put about the field by lot and then moved about, a little at a time, until everything is as it
-- has to be: inside the field, away from the pilot, gates apart, no way through another's gate, the ways between them
-- short and no steeper or tighter than the level has them. That is some thousand small steps, so it is done over many
-- pictures: maker.step() in each, until maker.done.
--
-- Places are metres from a point of the caller's, x and y along the ground; headings radians, clockwise from y.
-- It uses nothing of the goggles.
local elements = require("elements")
local V = vector.create
local sin, cos, pi, max, min, abs = math.sin, math.cos, math.pi, math.max, math.min, math.abs

local maker = {}
maker.VERSION = 1                                          -- another when what it makes, or how an element is flown, is another

-- size: metres across a gate. radius: the tightest turn from one element to the next. steep: metres up or down for one along.
-- must: what a course has; more: what it has some of besides.
-- small: what is other where the field is.
maker.LEVELS = {
    { name = "EASY", size = 8, radius = 15, steep = 0.2, spread = 3, must = { "wide_turn", "step_up", "step_down" }, more = { "wide_turn", "gate" }, some = 1,
      small = { radius = 12, must = { "turn" }, more = { "gate", "turn", "step_up", "step_down" }, some = 3 } },
    { name = "MEDIUM", size = 7, radius = 11, steep = 0.4, spread = 4, must = { "slalom", "hairpin", "climb", "dive" }, more = { "turn", "gate" }, some = 1,
      small = { radius = 10, must = { "hairpin", "climb", "dive" }, more = { "slalom", "turn" }, some = 1 } },
    { name = "HARD", size = 6, radius = 9, steep = 0.6, spread = 3, must = { "power_loop", "split_s", "dive_gate" }, more = { "ladder", "tight_slalom", "tight_hairpin" }, some = 2,
      small = { radius = 8, must = { "power_loop", "split_s" }, more = { "dive_gate", "ladder", "tight_hairpin" }, some = 2 } },
}
local SMALL = 95                                           -- metres: a field no larger than a square so wide is small

local COARSE = 5                                           -- metres between places looked at
local EDGE = 3                                             -- metres from the way to the field's edge, and from a gate's rim
local HOME = 15                                            -- metres from the pilot to anything
local APART = 13                                           -- metres between two gates of different elements
local PAST = 4.5                                           -- metres from a way to the rim of a gate it does not go through
local LONG = 30                                            -- metres between two elements that cost nothing
local GOOD = 12                                            -- what the ways between them may cost: over it another try is made, for a better one
local STEPS, TRIES = 1500, 5                               -- small steps of one try; tries before it has one element fewer
local STARTS = 60                                          -- beginnings drawn for each
local LEAST = 3                                            -- elements, with the start

-- ---- dice of its own: the same on every machine

local dice = 1
local function seed(n) dice = n % 2147483646 + 1 for _ = 1, 5 do dice = dice * 48271 % 2147483647 end end
local function unit() dice = dice * 48271 % 2147483647 return dice / 2147483647 end
local function between(a, b) return a + (b - a) * unit() end
local function pick(n) return min(n, 1 + unit() * n // 1) end

-- ---- how good it is where it is

local job                                                  -- what is being made
local els, cost                                            -- its elements; what each part of it costs

-- Metres from a place to the nearest edge of the field; under 0 outside.
local function room(x, y)
    local c = job.corners
    local near, inside = math.huge, false
    local a = c[#c]
    for _, b in c do
        local ax, ay = a.x, a.y
        local dx, dy, px, py = b.x - ax, b.y - ay, x - ax, y - ay
        local l = dx * dx + dy * dy
        local f = if l > 0 then min(1, max(0, (px * dx + py * dy) / l)) else 0
        local ex, ey = px - f * dx, py - f * dy
        near = min(near, ex * ex + ey * ey)
        if (b.y > y) ~= (ay > y) and px < (y - ay) / dy * dx then inside = not inside end
        a = b
    end
    return if inside then math.sqrt(near) else -math.sqrt(near)
end

local function place_cost(p, rim)
    local d = p - job.home
    return max(0, EDGE + rim - room(p.x, p.y)) + max(0, HOME + rim - math.sqrt(d.x * d.x + d.y * d.y))
end

local shapes = {}
local function shape(e)
    local key = `{e.kind} {e.side} {e.a}`
    local s = shapes[key]
    if not s then
        s = elements.shape(e.kind, e.side, e.a, COARSE)
        shapes[key] = s
    end
    return s
end

-- An element where it stands: its way, its gates, its end.
local function stand(e)
    local s = shape(e)
    local cs, sn = cos(e.h), sin(e.h)
    local function put(p) return V(e.x + p.x * cs + p.y * sn, e.y - p.x * sn + p.y * cs, e.z + p.z) end
    local ps, gs = table.create(#s.p), table.create(#s.gates)
    for i, p in s.p do ps[i] = put(p) end
    for i, g in s.gates do gs[i] = put(g.pos) end
    e.p, e.g, e.to, e.to_h = ps, gs, put(s.to), e.h + s.turn
    local c, rim = 0, job.level.size / 2
    for _, p in ps do c += place_cost(p, 0) end
    for _, p in gs do c += place_cost(p, rim) end
    e.alone = c
end

-- The way from element i on to the next.
local function link(i)
    local e, o = els[i], els[i % #els + 1]
    local lv = job.level
    local a, b = e.to, V(o.x, o.y, o.z)
    local reach = elements.join(a, e.to_h, b, o.h)
    local n = math.clamp(math.ceil(1.2 * vector.magnitude(b - a) / COARSE), 4, 24)
    local ps, c, long, turns = table.create(n), 0, 0, 0
    local was, way = a, V(sin(e.to_h), cos(e.to_h), 0)
    local step = 0
    for k = 1, n do
        local p = if k < n then elements.along(a, e.to_h, b, o.h, reach, k / n) else b
        if k < n then
            ps[k] = p
            c += place_cost(p, 0)
        end
        local d = p - was
        local l = max(0.01, vector.magnitude(d))
        local on = d / l
        local turn = math.acos(math.clamp(vector.dot(on, way), -1, 1))
        turns += turn
        -- (how tight it is there; at its first place only half of a step was turned in)
        c += 6 * max(0, turn * lv.radius / (if k == 1 then l / 2 else (l + step) / 2) - 1)
        c += 2 * max(0, abs(d.z) - lv.steep * l)
        long += l
        was, way, step = p, on, l
    end
    c += 6 * max(0, math.acos(math.clamp(vector.dot(V(sin(o.h), cos(o.h), 0), way), -1, 1)) * lv.radius / (step / 2) - 1)
    e.on, e.on_cost = ps, c
    e.soft = max(0, long - LONG) * 0.12 + max(0, turns - pi) * 1.5
end

local function near_cost(ps, gs, least)                    -- ways past the gates of others
    local c = 0
    for _, g in gs do
        for _, p in ps do
            local d = p - g
            local q = vector.dot(d, d)
            if q < least * least then c += least - math.sqrt(q) end
        end
    end
    return c
end

-- What two elements have to do with each other, a before b in the list.
local function pair(i, j)
    local a, b = els[i], els[j]
    local past = job.level.size / 2 + PAST
    local c = near_cost(a.g, b.g, APART)
    -- (where one goes on into the other they are as near as they are)
    c += near_cost(a.p, b.g, past) + near_cost(b.p, a.g, past)
    return c
end

-- The way after i, past the gates of j.
local function passing(i, j)
    return near_cost(els[i].on, els[j].g, job.level.size / 2 + PAST)
end

-- All of it worked out: els, cost, and their sums in job.
local function whole()
    cost = { pair = {}, on = {} }
    for _, e in els do stand(e) end
    for i in els do link(i) end
    local hard, soft = 0, 0
    for i, e in els do
        cost.pair[i], cost.on[i] = {}, {}
        hard += e.alone + e.on_cost
        soft += e.soft
        for j = i + 1, #els do
            cost.pair[i][j] = pair(i, j)
            hard += cost.pair[i][j]
        end
        for j = 1, #els do
            cost.on[i][j] = passing(i, j)
            hard += cost.on[i][j]
        end
    end
    job.hard, job.soft = hard, soft
end

-- Element i has moved: worked out as far as it takes to know whether all of it still costs no more than most. True:
-- it does, and it is so now. False: nothing is changed but the element itself.
local KEPT = { "p", "g", "to", "to_h", "alone", "on", "on_cost", "soft" }
local function moved(i, most)
    local n = #els
    local before = (i - 2) % n + 1
    local e, b = els[i], els[before]
    local hard = job.hard - e.alone - e.on_cost - b.on_cost
    local soft = job.soft - e.soft - b.soft
    for j = 1, n do
        if j ~= i then hard -= cost.pair[min(i, j)][max(i, j)] end
        hard -= cost.on[i][j] + cost.on[before][j]
        if j ~= i and j ~= before then hard -= cost.on[j][i] end
    end
    local was, was_on, was_on_cost, was_soft = {}, b.on, b.on_cost, b.soft
    for _, k in KEPT do was[k] = e[k] end
    local pairs_now, on_now, on_before, on_other = {}, {}, {}, {}
    local function good()
        stand(e)
        hard += e.alone
        if hard + soft > most then return false end
        link(before)
        link(i)
        hard += e.on_cost + b.on_cost
        soft += e.soft + b.soft
        for j = 1, n do
            if hard + soft > most then return false end
            if j ~= i then
                pairs_now[j] = pair(min(i, j), max(i, j))
                hard += pairs_now[j]
                if j ~= before then
                    on_other[j] = passing(j, i)
                    hard += on_other[j]
                end
            end
            on_now[j], on_before[j] = passing(i, j), passing(before, j)
            hard += on_now[j] + on_before[j]
        end
        return hard + soft <= most
    end
    if not good() then
        for _, k in KEPT do e[k] = was[k] end
        b.on, b.on_cost, b.soft = was_on, was_on_cost, was_soft
        return false
    end
    for j = 1, n do
        if j ~= i then cost.pair[min(i, j)][max(i, j)] = pairs_now[j] end
        if on_other[j] then cost.on[j][i] = on_other[j] end
        cost.on[i][j], cost.on[before][j] = on_now[j], on_before[j]
    end
    job.hard, job.soft = hard, soft
    return true
end

-- ---- one try

local function base(e, more)                               -- the height it begins at, its lowest place so much over the least
    local s = shape(e)
    local least = max(elements.KINDS[e.kind].low, job.floor + job.level.size / 2 + 1)
    return min(least + more, max(least, job.top - job.level.size / 2 - 1 - (s.high - s.low))) - s.low
end

local function fits(kind)                                  -- under the ceiling
    local s = elements.shape(kind, 1, 1, COARSE)
    return max(elements.KINDS[kind].low, job.floor + job.level.size / 2 + 1) + s.high - s.low + job.level.size / 2 + 1 <= job.top
end

-- Turned and put about its own middle, not about where it begins.
local function put(e, mx, my, h)
    local s = shape(e)
    local x, y = s.to.x / 2, s.to.y / 2
    e.h = h
    e.x, e.y = mx - x * cos(h) - y * sin(h), my + x * sin(h) - y * cos(h)
end
local function middle(e)
    local s = shape(e)
    local x, y = s.to.x / 2, s.to.y / 2
    return e.x + x * cos(e.h) + y * sin(e.h), e.y - x * sin(e.h) + y * cos(e.h)
end

-- What this number has in it: all its level is there for, and some of the rest by lot.
local function choose()
    local lv = job.level
    local list, more = {}, {}
    for _, k in lv.must do if fits(k) then table.insert(list, k) end end
    for _, k in lv.more do if fits(k) then table.insert(more, k) end end
    local want = #lv.must + lv.some
    while #more > 0 and #list < want do table.insert(list, table.remove(more, pick(#more))) end
    while #list < want do table.insert(list, "turn") end   -- (under a low ceiling there is less to have)
    job.list = list
end

local function begin_try()
    local lv = job.level
    -- What is in it, in an order by lot; what is flown upside down is not next to more of it where that can be helped.
    local list = table.clone(job.list)
    -- (one that found no room goes on with less: first without what is only there to go with the rest)
    while #list > job.count - 1 and #list > #lv.must do table.remove(list) end
    local steep = { power_loop = true, split_s = true, dive_gate = true }
    local order, worst = nil, math.huge
    for _ = 1, 8 do
        local o = table.clone(list)
        for i = #o, 2, -1 do local j = pick(i) o[i], o[j] = o[j], o[i] end
        while #o > job.count - 1 do table.remove(o) end
        local w = 0
        for i = 1, #o - 1 do if steep[o[i]] and steep[o[i + 1]] or o[i] == o[i + 1] then w += 1 end end
        if w < worst then order, worst = o, w end
    end
    table.insert(order, 1, "start")

    -- Round the middle of the field, the start on the pilot's side.
    local x0, y0, x1, y1 = math.huge, math.huge, -math.huge, -math.huge
    for _, c in job.corners do x0, y0, x1, y1 = min(x0, c.x), min(y0, c.y), max(x1, c.x), max(y1, c.y) end
    local cx, cy, rx, ry = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2, (y1 - y0) / 2
    local turn = if unit() < 0.5 then 1 else -1
    local first = math.atan2((job.home.x - cx) / rx, (job.home.y - cy) / ry)
    els = {}
    for i, kind in order do
        local t = first + turn * 2 * pi * (i - 1) / #order
        local k = between(0.5, 0.9)
        local e = { kind = kind, side = if unit() < 0.85 then turn else -turn, a = pick(5) / 5 }
        -- (its way in and its way out as much to the one side of the way round as to the other)
        put(e, cx + rx * k * sin(t), cy + ry * k * cos(t), math.atan2(turn * rx * cos(t), -turn * ry * sin(t)) - abs(shape(e).turn) * turn / 2 + between(-0.4, 0.4))
        e.z = base(e, between(0, lv.spread))
        els[i] = e
    end
    whole()
end

-- Metre by metre, the ways between the elements (their own are as tight as they are meant to be): what was only looked
-- at every few metres until now is nowhere far tighter than it is to be.
local function round_enough(made)
    local track = maker.build(made, job.number)
    local n, reach, least = #track.p, 3, 0.82 * job.level.radius
    for i = 1, n do
        if track.own[i] then continue end
        local a, b, c = track.p[(i - 1 - reach) % n + 1], track.p[i], track.p[(i - 1 + reach) % n + 1]
        local u, w = b - a, c - b
        local lu, lw = vector.magnitude(u), vector.magnitude(w)
        if math.acos(math.clamp(vector.dot(u, w) / (lu * lw), -1, 1)) * least > (lu + lw) / 2 then return false end
    end
    return true
end

local function finish(ok)
    maker.done, maker.ok, maker.made = true, ok, job.made
    job, els, cost = nil, nil, nil
end

local function small_step()
    -- First some beginnings by lot; the most promising of them is what it goes on from.
    if job.at < 0 then
        begin_try()
        if not job.first or job.hard + job.soft < job.first.hard + job.first.soft then job.first = { els = els, cost = cost, hard = job.hard, soft = job.soft } end
        job.at += 1
        if job.at == 0 then
            els, cost, job.hard, job.soft = job.first.els, job.first.cost, job.first.hard, job.first.soft
            job.first = nil
        end
        return
    end
    job.at += 1
    local left = 1 - job.at / STEPS                        -- from 1 to 0: bold first, careful later
    local i = pick(#els)
    local e = els[i]
    local x, y, h, z, side, a = e.x, e.y, e.h, e.z, e.side, e.a
    local was_h = h
    local how = unit()
    local mx, my = middle(e)
    if how < 0.08 then
        e.side = -e.side
        if elements.KINDS[e.kind].turns then put(e, mx, my, h - math.atan2(sin(shape(e).turn), cos(shape(e).turn))) end
    elseif how < 0.14 then e.a = pick(5) / 5
    elseif how < 0.2 then e.z = base(e, between(0, job.level.spread))
    else
        local far = 1.5 + 25 * left * left
        if how < 0.8 then mx, my = mx + between(-far, far), my + between(-far, far) end
        if how > 0.5 then h += between(-1, 1) * (0.1 + 1.2 * left) end
        if how > 0.96 then h += pi end
        put(e, mx, my, h)
    end
    h = was_h
    -- A step to something worse is taken now and then, less and less: else it stays in the first corner it finds.
    local most = job.hard + job.soft - (0.02 + 4 * left * left) * math.log(max(1e-9, unit()))
    if not moved(i, most) then e.x, e.y, e.h, e.z, e.side, e.a = x, y, h, z, side, a end
    if job.at < STEPS then return end
    if job.hard < 0.3 and (not job.best or job.soft < job.best) then
        local made = {}
        for k, o in els do made[k] = { kind = o.kind, side = o.side, a = o.a, x = o.x, y = o.y, h = o.h, z = o.z } end
        if round_enough(made) then job.best, job.made = job.soft, made end
    end
    job.at = -STARTS
    job.try += 1
    -- (good is good enough; with none so good after some tries it is the best of them)
    if job.best and (job.best < GOOD or job.try >= job.tries) then finish(true) return end
    if job.try >= job.tries then
        job.try = 0
        job.count -= 1
        if job.count < LEAST then finish(false) end
    end
end

-- ---- what the game does with it

-- what = { level = 1 to 3, number, corners = { the field's, in order }, home, floor, top (metres over the ground), tries (nil: a few) }
function maker.begin(what)
    local level = maker.LEVELS[what.level]
    local wide, a = 0, what.corners[#what.corners]
    for _, b in what.corners do
        wide += (a.x * b.y - b.x * a.y) / 2
        a = b
    end
    local small = math.sqrt(abs(wide)) < SMALL
    if small then
        local all = table.clone(level)
        for k, v in level.small do all[k] = v end
        level = all
    end
    seed(what.number * 7919 + what.level * 104729)
    job = { level = level, number = what.level, corners = what.corners, home = what.home, floor = what.floor, top = what.top, try = 0, tries = what.tries or TRIES, at = -STARTS, count = 1 + #level.must + level.some }
    choose()
    maker.done, maker.ok, maker.made = false, false, nil
end

function maker.stop() job, els, cost = nil, nil, nil maker.done, maker.ok = true, false end

function maker.step(n)
    for _ = 1, n do
        if maker.done then return end
        small_step()
    end
end
maker.done, maker.ok, maker.made = true, false, nil

-- The course of such elements, to be flown: { gates = { pos, on, facing, pitch, size, s, of, twin }, p, ups, s, long, names }.
-- s: metres along the way. rises: so much higher each element stands.
function maker.build(made, level, rises)
    local lv = maker.LEVELS[level]
    local track = { gates = {}, p = {}, ups = {}, s = {}, long = 0, names = {}, low = {}, own = {} }
    local function add(p, up, own)
        local n = #track.p
        if n > 0 then
            local d = vector.magnitude(p - track.p[n])
            if d < 0.01 then return end
            track.long += d
        end
        track.p[n + 1], track.ups[n + 1], track.s[n + 1] = p, up, track.long
        track.own[n + 1] = own
    end
    for i = 1, #made do
        local e = made[i]
        local kind = elements.KINDS[e.kind]
        local s = elements.shape(e.kind, e.side, e.a, 1)
        local cs, sn = cos(e.h), sin(e.h)
        local z = e.z + (rises and rises[i] or 0)
        local function turn(p) return V(p.x * cs + p.y * sn, -p.x * sn + p.y * cs, p.z) end
        local first = #track.gates
        track.names[i], track.low[i] = kind.name, kind.low
        local gate = 1
        for k, p in s.p do
            add(V(e.x, e.y, z) + turn(p), turn(s.ups[k]), true)
            while s.gates[gate] and s.gates[gate].i == k do
                local g = s.gates[gate]
                local on = turn(g.on)
                local flat = math.sqrt(on.x * on.x + on.y * on.y)
                table.insert(track.gates, { pos = V(e.x, e.y, z) + turn(g.pos), on = on, size = lv.size, s = track.long, of = i, twin = g.twin and first + g.twin,
                    facing = if flat > 0.1 then math.deg(math.atan2(on.x, on.y)) % 360 else math.deg(e.h) % 360, pitch = math.deg(math.atan2(on.z, flat)) })
                if g.twin then track.gates[first + g.twin].twin = #track.gates end
                gate += 1
            end
        end
        local o = made[i % #made + 1]
        local to, h = V(e.x, e.y, z) + turn(s.to), e.h + s.turn
        local h2 = o.h
        local b = V(o.x, o.y, o.z + (rises and rises[i % #made + 1] or 0))
        local reach = elements.join(to, h, b, h2)
        local n = max(4, math.ceil(1.3 * (vector.magnitude(b - to) + 2 * reach)))
        for k = 1, n - (if i == #made then 1 else 0) do add(elements.along(to, h, b, h2, reach, k / n), V(0, 0, 1), false) end
    end
    return track
end

return maker
