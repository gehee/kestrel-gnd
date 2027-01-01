-- The course's gates: hoops of light. The next one shines, with rings that slide in to its middle and its number
-- over it; the one after it is in the second colour, the others are quiet. One flown through flares for a moment.
local look = require("look")
local numbers = require("numbers")
local V = vector.create

-- A hoop's light, in widths for the distance: far off a line stays as wide as can be seen, very near it gets no
-- wider than it should. Up to UPTO[k] metres it is number k, and the last one for all the rest.
local UPTO = { 4.2, 6, 8.7, 72, 105, 155, 230, 340 }
local glow, core = {}, {}
for k = 1, #UPTO + 1 do
    glow[k] = assets.model(`assets/glow_{k}.glb`)
    core[k] = assets.model(`assets/core_{k}.glb`)
end
local pane = assets.model("assets/pane.glb")
local slide = assets.model("assets/slide.glb")
local heart = assets.model("assets/heart.glb")

local MADE = 6                                             -- metres across, as the models are
local FLARE = 0.6                                          -- seconds
local LIGHT = { 1, 0.62, 0.3 }                             -- the next gate, the one after it, the others
local GLOW = { 1, 0.85, 0.42 }
local PANE = { 0.55, 0.28, 0.1 }

local gates = {}
local up = {}                                              -- for each gate, what there is of it
local rings = {}                                           -- the rings that slide in, for the next and the one after it
local plates = { numbers.new(), numbers.new() }
local aim                                                  -- on a made course: what the goggles' arrow points at, where it is not the gate
local passed = {}                                          -- when each was last flown through

function gates.lost()
    up, rings, aim = {}, {}, nil
    for _, w in plates do w:lost() end
end

function gates.passed(n) passed[n] = time.now end
function gates.other() passed = {} end                     -- another course

local function level(was, d)
    local k = 1
    while UPTO[k] and d > UPTO[k] do k += 1 end
    -- (at the edge of two it keeps the one it has)
    if was and math.abs(was - k) == 1 then
        local edge = UPTO[math.min(was, k)]
        if math.abs(d - edge) < 0.06 * edge then return was end
    end
    return k
end

-- All of it away; the next picture has it again.
function gates.clear()
    for _, g in up do for _, t in { g.glow, g.core, g.pane } do t:remove() end end
    for _, r in rings do
        r.heart:remove()
        for q = 1, 3 do r[q]:remove() end
    end
    if aim then aim:remove() end
    for _, w in plates do w:hide() end
    gates.lost()
end

local function remove(g)
    for _, t in { g.glow, g.core, g.pane } do t:remove() end
end

local function hoop(i, at, rank, colour, text, eye)
    local g = up[i]
    local d = vector.magnitude(at.pos - eye)
    local k = level(g and g.level, math.sqrt(d * d + at.size * at.size / 4))
    if g and g.level ~= k then
        g.glow:remove()
        g.core:remove()
    end
    if not g or g.level ~= k then
        local spot = { at = at.pos }
        g = { level = k, pane = g and g.pane or scene.add(pane, { place = spot }),
              glow = scene.add(glow[k], { place = spot }), core = scene.add(core[k], { place = spot }) }
        up[i] = g
    end
    local since = time.now - (passed[i] or -100)
    local flare = if since >= 0 and since < FLARE then 1 - since / FLARE else 0
    -- (what stands as it stood is not set again: most gates, in most pictures)
    if g.pos ~= at.pos or g.facing ~= at.facing or g.pitch ~= at.pitch or g.size ~= at.size or g.rank ~= rank or g.colour ~= colour or flare > 0 or g.flare then
        g.pos, g.facing, g.pitch, g.size, g.rank, g.colour, g.flare = at.pos, at.facing, at.pitch, at.size, rank, colour, flare > 0
        local scale = at.size / MADE
        for t, m in { [g.glow] = glow[k], [g.core] = core[k], [g.pane] = pane } do
            t.pos, t.facing, t.pitch, t.size = at.pos, at.facing, at.pitch or 0, look.side(m) * scale
        end
        g.glow.tint, g.glow.alpha = colour, math.min(1, GLOW[rank] * (1 + 1.5 * flare))
        g.core.tint, g.core.alpha = look.mix(colour, text, 0.35 + 0.5 * flare), LIGHT[rank]
        g.pane.tint, g.pane.alpha = colour, math.min(1, PANE[rank] * (0.35 + 1.6 * flare))
    end
end

-- The three rings on their way in, and the small one in the middle: that is what the goggles' arrow points at.
local function inside(rank, at, colour)
    local r = rings[rank]
    if not r then
        r = { heart = scene.add(heart, { place = { at = at.pos }, target = rank == 1 and not aim }) }
        for q = 1, 3 do r[q] = scene.add(slide, { place = { at = at.pos } }) end
        rings[rank] = r
    end
    local scale = at.size / MADE
    r.heart.pos, r.heart.facing, r.heart.pitch, r.heart.size = at.pos, at.facing, at.pitch or 0, look.side(heart) * scale
    r.heart.tint, r.heart.alpha = colour, 0.9 * PANE[rank]
    for q = 1, 3 do
        local t, ph = r[q], (q / 3 - time.now * 0.25) % 1
        t.pos, t.facing, t.pitch, t.size = at.pos, at.facing, at.pitch or 0, look.side(slide) * scale * math.max(0.05, 0.95 * ph)
        t.tint, t.alpha = colour, if ph < 0.12 then 0 else 0.7 * PANE[rank] * math.sin(ph * math.pi)
    end
end

local function number(rank, i, at, colour, dark, eye, more)
    local over = at.pos + V(0, 0, at.size / 2 * math.cos(math.rad(at.pitch or 0)) + 1.25 + (more or 0))
    local d = vector.magnitude(at.pos - eye)
    if d <= 5 then plates[rank]:hide() return end
    local high = math.clamp(0.9, 22 * d / look.LENS, 64 * d / look.LENS)
    plates[rank]:show(i, over, high, colour, dark, if rank == 1 then 1 else 0.65)
end

-- to: where the pilot is to fly to now, on a made course (the way to a gate may lead round it first); nil: to the gate.
function gates.update(places, nextOne, colours, eye, to)
    local n = #places
    if (to ~= nil) ~= (aim ~= nil) then                    -- (the first target there is has the arrow: all of them anew)
        gates.clear()
        if to then aim = scene.add(heart, { place = { at = to }, size = 0.3, alpha = 0, target = true }) end
    end
    if aim then aim.pos = to end
    for i, g in up do
        if i > n then remove(g) up[i] = nil end
    end
    for i, at in places do
        local rank = math.min(3, (i - nextOne) % n + 1)
        local colour = if rank == 1 then colours.next elseif rank == 2 and n > 2 then colours.after else colours.quiet
        -- (one that is flown through twice is there once, as the sooner of the two)
        local twin = at.twin and math.min(3, (at.twin - nextOne) % n + 1)
        if twin and (twin < rank or twin == rank and at.twin < i) then
            if up[i] then remove(up[i]) up[i] = nil end
            if rank < 3 then number(rank, i, at, colour, colours.dark, eye, 2.4) end
            continue
        end
        hoop(i, at, rank, colour, colours.text, eye)
        up[i].pane.target = if aim then "dot" else false
        if rank < 3 then
            inside(rank, at, colour)
            number(rank, i, at, colour, colours.dark, eye)
        end
    end
    for rank = math.min(2, n) + 1, 2 do
        plates[rank]:hide()
        local r = rings[rank]
        if r then
            r.heart:remove()
            for q = 1, 3 do r[q]:remove() end
            rings[rank] = nil
        end
    end
end

return gates
