-- What stands on a world: pines and broad-leaved trees, bushes, boulders and houses, from their models. Each is of a few
-- triangles from afar. Their light is painted on them: they all face the same way.
local u = require("util")
local V = vector.create
local norm = vector.magnitude

local props = {}
local FAR = 46                                    -- from here on a thing is a few faces
local HOUSE = 1.78                                -- a house's height, where half its length is one metre

local function load(name)
    local m = assets.model("assets/" .. name .. ".glb")
    return { model = m, side = math.max(m.length, m.width, m.height) }
end
local NEAR = {
    pine = { load("pine1"), load("pine2"), load("pine3") }, leafy = { load("leafy1"), load("leafy2") },
    boulder = { load("boulder1"), load("boulder2") }, bush = { load("bush1") }, house = { load("house1"), load("house2"), load("house3") },
}
local far_pine, far_leafy = load("pine-far"), load("leafy-far")
local AFAR = {
    pine = { far_pine, far_pine, far_pine }, leafy = { far_leafy, far_leafy },
    house = { load("house1-far"), load("house2-far"), load("house3-far") },
}
local TURN = { 0.35, 1.40, 2.45 }                 -- of the houses' ridges (make_worlds.py)

-- list: { kind, at (its foot, as in util.luau), h, r, pick (any whole number) }
function props.new(list)
    local p = { list = list }
    local crowds = {}                             -- by model
    local shown = false
    local turn = 0

    function p:put()                              -- once for every flight
        crowds = {}
        for _, o in list do
            local near = NEAR[o.kind]
            local which = o.pick % #near + 1
            o.near, o.far = near[which], if AFAR[o.kind] then AFAR[o.kind][which] else near[which]
            for _, m in { o.near, o.far } do
                local c = crowds[m]
                if not c then c = { count = 0 }; crowds[m] = c end
            end
            for _, m in if o.near == o.far then { o.near } else { o.near, o.far } do
                crowds[m].count += 1
                o[m] = crowds[m].count
            end
            o.tone = u.vary(V(0.96, 0.96, 0.96), { within = function(_, a, b) return a + (b - a) * ((o.pick // 7 % 1000) / 1000) end }, 0.10)
            o.now = nil
        end
        for m, c in crowds do c.crowd = scene.many(m.model, c.count, { size = 1, alpha = 0, rises = true }) end
        shown = false
    end
    function p:step(eye, w)                       -- in every picture: a part of them each time
        local n = #list
        if n == 0 then return end
        if not shown and w.state ~= "waiting" then
            shown = true
            for _, c in crowds do c.crowd.alpha = 1 end
        end
        for _ = 1, math.min(n, if w.state == "over" then 30 else 60) do
            turn = turn % n + 1
            local o = list[turn]
            local d = norm(o.at - eye)
            local m = if d > (if o.now == o.far then FAR - 3 else FAR + 3) then o.far else o.near
            if m ~= o.now or math.abs(d - o.d) > 12 then
                if o.now and o.now ~= m then crowds[o.now].crowd:hide(o[o.now]) end
                o.now, o.d = m, d
                local scale = if o.kind == "house" then o.h / HOUSE else o.h
                crowds[m].crowd:put(o[m], u.out(o.at), 0, math.max(0.02, scale * m.side))
                local k = u.haze(d)
                crowds[m].crowd:paint(o[m], o.tone * (1 - k) + u.HAZE * (k * 2.6))
            end
        end
    end
    -- Where smoke comes out of a house.
    function p.chimney(o)
        local s = o.h / HOUSE
        local a = TURN[o.pick % 3 + 1]
        local x, y = 0.45 * s, -0.12 * 0.78 * s
        return o.at + V(math.cos(a) * x - math.sin(a) * y, math.sin(a) * x + math.cos(a) * y, -1.12 * o.h)
    end
    return p
end

return props
