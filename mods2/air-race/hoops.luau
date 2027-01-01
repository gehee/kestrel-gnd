-- The gates: hoops of light. The next one shines, with rings that slide in to its middle; the one after it is in the
-- second colour, the third is quiet. (They are AR Gates' own.)
local look = require("look")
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

local ACROSS = 6                                           -- metres, the opening: as the models are
local LIGHT = { 1, 0.62, 0.3 }                             -- the next gate, the one after it, the third
local GLOW = { 1, 0.85, 0.42 }
local PANE = { 0.55, 0.28, 0.1 }

local hoops = {}
local shown = {}                                           -- for each gate, what there is of it

function hoops.lost() shown = {} end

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

local function stand(thing, g, model, size)
    thing.pos, thing.facing, thing.size = g.pos, math.deg(g.heading) + 180, look.side(model) * (size or 1)
end

-- all: the gates that are up. margin(g): how far past its edge the opening of one still counts.
function hoops.show(all, colours, margin)
    for g, h in shown do
        if not table.find(all, g) then
            for key in h.parts do look.drop(h.parts, key) end
            shown[g] = nil
        end
    end
    for rank, g in all do
        local h = shown[g]
        if not h then
            h = { parts = {} }
            shown[g] = h
        end
        local spot = { place = { at = g.pos } }
        local d = vector.magnitude(g.pos - drone.pos)
        h.level = level(h.level, math.sqrt(d * d + ACROSS * ACROSS / 4))
        local colour = if rank == 1 then colours.next elseif rank == 2 then colours.after else colours.quiet

        -- Its opening: flown through, mode.pass says so. The goggles' arrow points at the next one.
        local disc = look.put(h.parts, "pane", pane, spot)
        if disc.data.gate ~= g then
            disc.data.gate = g
            disc.through = { ACROSS, ACROSS }
        end
        disc.margin = margin(g)
        disc.target = if rank == 1 then true else "dot"
        stand(disc, g, pane)
        disc.tint, disc.alpha = colour, 0.35 * PANE[rank]

        local light, line = look.put(h.parts, "glow", glow[h.level], spot), look.put(h.parts, "core", core[h.level], spot)
        stand(light, g, glow[h.level])
        stand(line, g, core[h.level])
        light.tint, light.alpha = colour, GLOW[rank]
        line.tint, line.alpha = look.mix(colour, colours.text, 0.35), LIGHT[rank]

        -- The three rings on their way in, and the small one in the middle.
        if rank < 3 then
            local middle = look.put(h.parts, "heart", heart, spot)
            stand(middle, g, heart)
            middle.tint, middle.alpha = colour, 0.9 * PANE[rank]
            for q = 1, 3 do
                local t, ph = look.put(h.parts, q, slide, spot), (q / 3 - time.now * 0.25) % 1
                stand(t, g, slide, math.max(0.05, 0.95 * ph))
                t.tint, t.alpha = colour, if ph < 0.12 then 0 else 0.7 * PANE[rank] * math.sin(ph * math.pi)
            end
        end
    end
end

return hoops
