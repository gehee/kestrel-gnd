-- Water that falls, spray where it lands, and smoke: pieces of a few models that move down (or up) and begin again.
local u = require("util")
local V = vector.create
local norm = vector.magnitude
local sin, cos, max, min, exp, pi = math.sin, math.cos, math.max, math.min, math.exp, math.pi

local water = {}
local sheet = assets.model("assets/fall.glb")      -- two metres wide, TALL high: streaks, thin at its sides
local puff = assets.model("assets/puff.glb")
local SIDE = max(sheet.length, sheet.width, sheet.height)
local TALL = sheet.height
local PUFF = max(puff.length, puff.width, puff.height) / 2

-- o: top (a place), long (m down), wide (to each side), out (the way it faces; nil: to the pilot), down (its way; nil: straight),
-- into (m from its top until all of it is there), away (m before its end from where it goes).
function water.fall(o)
    local f = {}
    local tall = TALL * o.wide
    local many = math.ceil(o.long / tall) + 1
    local down = o.down or V(0, 0, 1)
    local layers = {}
    for i, l in { { speed = 7.2, wide = 1.10, back = 0.0, alpha = 0.72, tone = 0.92 }, { speed = 9.4, wide = 0.80, back = 0.16, alpha = 0.60, tone = 1.04 } } do
        layers[i] = { crowd = scene.many(sheet, many, { size = 1 }), l = l, was = table.create(many, 0) }
    end
    local spray = if o.spray then scene.many(puff, 9, { size = 1, faces_you = true }) else nil
    -- seen: 0 to 1, how much of it is there; hazy: how much haze is before it.
    function f:step(eye, seen)
        local t = time.now
        local to = eye - o.top
        local face = o.out or u.unit(V(to.x, to.y, 1e-6))
        local facing = math.deg(math.atan2(face.y, face.x))
        local d = norm(o.top + down * (o.long / 2) - eye)
        local k = u.haze(d)
        local near = u.clamp(0.45 + (norm(V(to.x, to.y, 0)) - 3) / 16, 0.45, 1)      -- (near, the way through it shows)
        for _, y in layers do
            local l = y.l
            local h = tall * l.wide
            local c = V(1, 1, 1) * (l.tone * (1 - k)) + u.HAZE * k
            for i = 1, many do
                local s = (t * l.speed + (i - 1) * h) % (many * h)
                local mid = s - h / 2
                local a = u.clamp(mid / o.into, 0, 1) * u.clamp((o.long - mid) / o.away, 0, 1) * seen * near * l.alpha
                if a < 0.02 or mid < 0 or mid > o.long then
                    y.crowd:hide(i)
                else
                    local out = 0.15 + 0.9 * (1 - exp(-mid / 3)) + l.back
                    y.crowd:put(i, u.out(o.top + down * mid + face * out), facing, l.wide * o.wide * SIDE)
                    y.crowd:paint(i, c, a)
                end
            end
        end
        if spray then
            local foot = o.top + down * o.long
            for i = 0, 8 do
                local s = (t * 0.55 + i * 0.111) % 1
                local a = i * 2.4
                spray:put(i + 1, u.out(foot + V(cos(a), sin(a), 0) * (0.6 + s) + V(0, 0, -0.3 - 1.6 * s)), nil, (0.5 + 1.3 * s) * 2 * PUFF)
                spray:paint(i + 1, u.lerp(u.FOAM, u.HAZE, k), 0.36 * min(1, s * 5) * (1 - s) * seen)
            end
        end
    end
    function f:remove()
        for _, y in layers do y.crowd:remove() end
        if spray then spray:remove() end
    end
    return f
end

-- Smoke from some chimneys: thin, and gone 4 m up. from: places; turns: a figure for each.
function water.smoke(from)
    local EACH = 5
    local f = {}
    if #from == 0 then function f:step() end; return f end
    local crowd = scene.many(puff, #from * EACH, { size = 1, faces_you = true })
    function f:step(eye, w)
        for i, p in from do
            local d = norm(p - eye)
            local by = if d < 8 or d > 110 or not w:there(p) then 0 else min(1, (d - 8) / 6)
            for k = 1, EACH do
                local at = (i - 1) * EACH + k
                if by == 0 then crowd:hide(at) else
                    local s = (time.now * 0.16 + k * 0.2 + i * 0.37) % 1
                    crowd:put(at, u.out(p + V(0, 0, -4 * s) + u.along(0.7) * (1.5 * s * s) + u.along(i) * (0.18 * sin(s * 9 + k))), nil, (0.16 + 0.55 * s) * 2 * PUFF)
                    crowd:paint(at, V(0.82, 0.82, 0.86), 0.34 * min(1, s * 6) * (1 - s) * by)
                end
            end
        end
    end
    return f
end

return water
