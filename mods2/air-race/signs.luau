-- What a gate asks for: the quad as it is to be held, drawn in the gate, its number, points and name over it; and after
-- a pass, how it was flown over how it was asked for.
local look = require("look")
local course = require("course")
local V = vector.create

local LINES = { 0.027, 0.037, 0.05 }                       -- half a line's width, of a drawing with a radius of 1
local drawing = {}
for _, name in { "behind", "above", "nose", "left45", "right45", "left90", "right90", "over" } do
    drawing[name] = {}
    for k = 1, #LINES do drawing[name][k] = assets.model(`assets/{name}_{k}.glb`) end
end
local halo = assets.model("assets/halo.glb")
local disc = assets.model("assets/disc.glb")
local degree = assets.model("assets/degree.glb")
local plate = assets.picture("assets/plate.png")
local figure = {}
for i = 0, 9 do figure[i] = assets.picture(`assets/figure_{i}.png`) end

local RADIUS = 3
local READOUT = 1.6                                        -- seconds a pass is read
local BLIND = 25                                           -- metres: from so far off a gate that is out of sight
local HIGH, SIZE = 0.30, 46                                -- the readout: so far down the picture, a drawing so large (pixels)

local signs = {}
local slots = { {}, {}, {} }                               -- what there is for the next gate, the one after it, and the readout
local last = nil                                           -- the last gate flown through: { gate, at, held, off, got, most, said }

function signs.lost() slots = { {}, {}, {} } end
function signs.clear() last = nil end
function signs.flown(gate, at, held, off, got, most, said) last = { gate = gate, at = at, held = held, off = off, got = got, most = most, said = said } end
function signs.missed() last = nil end

local function clear(s) for key in s do look.drop(s, key) end end

local function in_picture(p)
    local x, y = look.at(p)
    return look.inside(x, y, 0)
end

-- ---- words

-- How wide the goggles' letters are, of their height.
local WIDE = { [" "] = 0.263, ["0"] = 0.644, ["1"] = 0.374, ["2"] = 0.566, ["3"] = 0.595, ["4"] = 0.571, ["5"] = 0.598, ["6"] = 0.614, ["7"] = 0.514, ["8"] = 0.63, ["9"] = 0.619,
    E = 0.598, F = 0.568, G = 0.668, H = 0.69, I = 0.266, L = 0.553, O = 0.692, R = 0.667, S = 0.629, T = 0.576, V = 0.642 }
local function wide(s)
    local w = 0
    for c in string.gmatch(s, ".") do w += WIDE[c] or 0.6 end
    return w
end

-- Words with their middle at x and standing on y; d: so far off in the world, or nil: they stay in the picture. The
-- letters over a thing have no sign of degrees: a small ring is put where one is.
local function say(s, key, text, x, y, size, colour, d)
    local before, after = string.match(text, "^(.-)°(.*)$")
    local plain = if before then before .. " " .. after else text
    local t = look.put(s, key, degree, { place = { at = drone.pos }, alpha = 0, size = 0.01, in_view = d == nil })
    if t.label ~= plain then t.label = plain end
    t.label_size, t.label_tint = size, colour
    t.pos = if d then look.behind(x, y + 0.7 * size, d) else view.at(x / 1920, y / 1080, 1)   -- (over a thing they stand a little higher than it is)
    local sign = key .. "°"
    if not before then look.drop(s, sign) return end
    local far = d or 1
    local r = look.put(s, sign, degree, { place = { at = drone.pos }, in_view = d == nil })
    local rx, ry = x + (wide(before) + WIDE[" "] / 2 - wide(plain) / 2) * size, y - 0.58 * size
    r.pos = if d then look.behind(rx, ry, d) else view.at(rx / 1920, ry / 1080, 1)
    if d then r.facing, r.pitch, r.roll = look.upright() else r.facing = 180 end
    r.size, r.tint = look.side(degree) * size * far / look.LENS, colour
end
local function hush(s, key)
    look.drop(s, key)
    look.drop(s, key .. "°")
end

-- A gate's number: figures on a dark plate, upright in the picture however the quad leans.
local function number(s, n, pos, high, colour, dark, alpha)
    local digits = string.split(tostring(n), "")
    local facing, pitch, roll = look.upright()
    local ahead = view.way(0.5, 0.5)
    local right = vector.normalize(view.way(0.6, 0.5) - view.way(0.4, 0.5))
    local function put(key, picture, at, size, tint)
        local t = look.put(s, key, picture, { place = { at = at } })
        t.pos, t.facing, t.pitch, t.roll, t.size, t.tint, t.alpha = at, facing, pitch, roll, size, tint, alpha
    end
    put("plate", plate, pos, high, dark)
    local tall = 0.58 * high
    for i = 1, 2 do
        local c = digits[i]
        if c then put(`figure{i}`, figure[tonumber(c)], pos - ahead * 0.05 + right * ((i - (#digits + 1) / 2) * 0.78 * tall), 1.3 * tall, colour) else look.drop(s, `figure{i}`) end
    end
end
local function no_number(s) for _, key in { "plate", "figure1", "figure2" } do look.drop(s, key) end end

-- ---- drawings

-- How it stands: at pos, looking that way (its front to the pilot); size: metres from its middle to a propeller's end.
local function stand(t, model, pos, facing, pitch, roll, size, tint, alpha)
    t.pos, t.facing, t.pitch, t.roll = pos, facing, pitch, roll
    t.size, t.tint, t.alpha = look.side(model) * size, tint, alpha
end

-- The quad held at so many degrees of what a gate asks about, from where that is seen best.
local function quad(s, key, gate, held, k, pos, facing, pitch, size, ink, nose, alpha, in_view)
    local spun = gate.move == "backward"
    local model = drawing[if spun then "above" else "behind"][k]
    local options = { place = { at = pos }, in_view = in_view }
    stand(look.put(s, key, model, options), model, pos, facing, pitch, -held, size, ink, alpha)
    if spun then
        model = drawing.nose[k]
        stand(look.put(s, key .. "nose", model, options), model, pos, facing, pitch, -held, size, nose, alpha)
    else look.drop(s, key .. "nose") end
end
local function no_quad(s, key)
    look.drop(s, key)
    look.drop(s, key .. "nose")
end

-- The arrow from upright round to what is asked for; either way round, where that is half a turn.
local function arrow_of(g)
    if g.move == "level" then return nil end
    if g.side == 0 then return drawing.over end
    return drawing[(if g.side > 0 then "right" else "left") .. (if g.move == "bank45" then "45" else "90")]
end

-- The second gate seen on or against the first: only its hoop then, so that what the first asks for is read. Once the
-- quad is all but in the first, it is the second that matters.
local function in_the_way(a, b)
    local da, db = vector.magnitude(a.pos - drone.pos), vector.magnitude(b.pos - drone.pos)
    local ax, ay = look.at(a.pos)
    local bx, by = look.at(b.pos)
    if not ax or not bx or da < 8 then return false end
    return math.sqrt((bx - ax) ^ 2 + (by - ay) ^ 2) < look.LENS * RADIUS * (1.1 / da + 1.1 / db) + 40
end

local function sketch(s, g, rank, colour, colours, match)
    local x, y = look.at(g.pos)
    if not look.inside(x, y, 200) then return false end
    local d = vector.magnitude(g.pos - drone.pos)
    -- As large as the gate has room for, and never too small to read.
    local size = math.max(2.2, (if rank == 1 then 48 else 38) * d / look.LENS)
    local w = math.max(if rank == 1 then 2.4 else 1.6, look.LENS * 0.055 / d * size / 2.2) * d / look.LENS / size
    local k = if w < 0.032 then 1 elseif w < 0.043 then 2 else 3
    -- Turned to the pilot, all but this much, so that it is not squeezed flat from the side.
    local e = g.pos - drone.pos
    local from = math.deg(math.atan2(e.x, e.y))
    local lean = math.clamp((math.deg(g.heading) - from + 180) % 360 - 180, -35, 35)
    local facing = from + lean + 180
    local near = math.clamp((d - 4) / 8, 0.25, 1)          -- out of the way as it is flown through
    local alpha = near * (if rank == 1 then 1 else 0.75)
    local pos = g.pos - e * math.min(0.2, 0.3 / math.max(d, 0.1))      -- (a little before the hoop's own light)
    if match then
        stand(look.put(s, "halo", halo, { place = { at = pos } }), halo, g.pos + e * (0.3 / d), facing, 0, 0, 1.5 * size, colours.next, 0.35 * near)
    else look.drop(s, "halo") end
    local arrow = arrow_of(g)
    if arrow then stand(look.put(s, "arrow", arrow[k], { place = { at = pos } }), arrow[k], pos, facing, 0, 0, size, colour, alpha) else look.drop(s, "arrow") end
    local ink = if match then colours.next else colours.text
    quad(s, "quad", g, course.ask(g), k, pos, facing, 0, size, ink, if match then ink else colour, alpha, false)
    return true
end
local function no_sketch(s)
    look.drop(s, "halo")
    look.drop(s, "arrow")
    no_quad(s, "quad")
end

-- Its number on a plate over it, then its points and what it asks for.
local function words(s, g, rank, colour, colours, points, name)
    local d = vector.magnitude(g.pos - drone.pos)
    local cx, cy = look.at(g.pos)
    local over = g.pos + V(0, 0, RADIUS + 1.25)
    local u, v = look.at(over)
    if d < 7 or not u or not look.inside(cx, cy, 0) then return false end
    local high = math.min(64, math.max(22, look.LENS * 0.9 / d))
    if look.inside(u, v, 0) then number(s, course.done + rank, over, high * d / look.LENS, colour, colours.dark, if rank == 1 then 1 else 0.65) else no_number(s) end
    -- Clear of the gate whichever way it leans in the picture.
    local big, small = if rank == 1 then 54 else 34, if rank == 1 then 30 else 0
    local half, tall = 0.32 * math.max(big * 3, small * utf8.len(name)), (big + small) * 0.6
    local fx, fy = u - cx, v - cy
    local l = math.sqrt(fx * fx + fy * fy)
    if l < 1 then fx, fy = 0, -1 else fx, fy = fx / l, fy / l end
    -- (the drawing is never smaller than so much, the gate may be)
    local off = math.max(l + 0.6 * high, if rank == 1 then 66 else 50) + half * math.abs(fx) + tall * math.abs(fy) + 6
    local x, y = cx + fx * off, cy + fy * off
    -- Not under the panel at the top, nor what the last gate gave: then below the gate.
    local top = if last and time.now - last.at < READOUT then 440 else 330
    if y < top and math.abs(x - 960) < 480 then x, y = cx - fx * off, math.max(top, cy - fy * off) end
    if not look.inside(x, y, 20) then
        hush(s, "points")
        hush(s, "name")
        return true
    end
    say(s, "points", tostring(points), x, y + (if rank == 1 then 0.1 else 0.35) * big, big, colour, d)
    if rank == 1 then say(s, "name", name, x, y + 0.1 * big + small * 1.1, 30, colours.text, d) else hush(s, "name") end
    return true
end

-- all: the gates that are up. points(g), name(g): what one gives and is called; full(g): so near to what it asks is right.
function signs.show(all, colours, points, name, full)
    for rank = 1, 2 do
        local g, s = all[rank], slots[rank]
        if s.of ~= nil and s.of ~= g then clear(s.parts) end
        s.of = g
        s.parts = s.parts or {}
        local p = s.parts
        if not g or (rank == 2 and in_the_way(all[1], g)) then
            clear(p)
        else
            local colour = if rank == 1 then colours.next else colours.after
            local match = rank == 1 and course.off ~= nil and math.abs(course.off) <= full(g)
            if not sketch(p, g, rank, colour, colours, match) then no_sketch(p) end
            if not words(p, g, rank, colour, colours, points(g), name(g)) then
                hush(p, "points")
                hush(p, "name")
                no_number(p)
            end
        end
    end
end

-- Through one: how it was flown, over how it was asked for. And for a gate that is out of the picture by the time it is
-- flown through, how the nose is as it is turned.
function signs.readout(all, colours, full)
    local s = slots[3]
    local g, held, off, a, read = nil, 0, 0, 1, false
    if last and time.now - last.at < READOUT then
        g, held, off, read = last.gate, last.held, last.off, true
        a = math.min(1, (READOUT - (time.now - last.at)) / 0.3)
    elseif all[1] and course.off and all[1].move == "backward" and vector.magnitude(all[1].pos - drone.pos) < BLIND and not in_picture(all[1].pos) then
        g, held, off = all[1], course.held, course.off
    end
    if not g then clear(s) return end
    local pos = view.at(0.5, HIGH, 2)
    local pitch = -math.deg(math.asin(pos.z / 2))
    local size = SIZE * 2 / look.LENS
    stand(look.put(s, "disc", disc, { place = { at = pos }, in_view = true }), disc, pos * 1.02, 180, pitch, 0, 1.22 * size, colours.dark, 0.62 * a)
    local ink = if math.abs(off) <= full(g) then colours.next else colours.text
    quad(s, "asked", g, course.ask(g), 3, pos * 1.01, 180, pitch, size, colours.after, colours.after, 0.55 * a, true)
    quad(s, "flown", g, held, 3, pos, 180, pitch, size, ink, ink, a, true)
    if not read then
        hush(s, "won")
        hush(s, "said")
        return
    end
    -- The points won and how far off it was, to each side of the drawing.
    local won, side, y = "+" .. last.got, SIZE * 1.22 + 18, 1080 * HIGH
    local colour = if last.got == last.most then colours.next elseif last.got > 0 then colours.text else colours.warn
    say(s, "won", won, 960 - side - 0.32 * 56 * #won, y + 20, 56, colour)
    say(s, "said", last.said, 960 + side + 0.32 * 34 * utf8.len(last.said), y + 12, 34, colour)
end

return signs
