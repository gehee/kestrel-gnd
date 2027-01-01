-- The faces of a world, some ten thousand of them, as shapes for the graphics chip. They are shared out into tiles, so
-- that what is out of the picture costs nothing. The goggles have all of them before the first is seen.
-- Each face has three colours of its own, its light in them; that of the haze is each tile's tint.
local u = require("util")
local V = vector.create
local dot, norm = vector.dot, vector.magnitude
local max, min, abs = math.max, math.min, math.abs

local skin = {}
local MOST = 1500                                 -- faces in a tile, at the most

-- So many shapes, made while the script is read. options: as assets.mesh has them.
function skin.pool(count, options)
    local pool = {}
    for i = 1, count do pool[i] = assets.mesh({ V(0, 0, 0), V(0.01, 0, 0), V(0, 0.01, 0) }, { 1, 2, 3 }, options) end
    return pool
end

function skin.new(pool, material)
    local s = { tiles = {}, count = 0, cover = 1 }
    local fa, fb, fd, ca, cb, cd = {}, {}, {}, {}, {}, {}
    local ua, ub, ud = nil, nil, nil              -- places in a picture, where they are given

    -- One more face: its corners (against the clock, seen from the front) and their colours.
    function s:add(a, b, d, c1, c2, c3, u1, u2, u3)
        local n = self.count + 1
        self.count = n
        fa[n], fb[n], fd[n], ca[n], cb[n], cd[n] = a, b, d, c1, c2, c3
        if u1 then
            if not ua then ua, ub, ud = {}, {}, {} end
            ua[n], ub[n], ud[n] = u1, u2, u3
        end
    end
    function s:quad(a, b, c, d, colour) self:add(a, b, c, colour, colour, colour); self:add(a, c, d, colour, colour, colour) end

    local function tile(list)
        local lo, hi, sum = V(1e9, 1e9, 1e9), V(-1e9, -1e9, -1e9), V(0, 0, 0)
        for _, i in list do
            lo, hi = vector.min(lo, fa[i], fb[i], fd[i]), vector.max(hi, fa[i], fb[i], fd[i])
            sum += ca[i] + cb[i] + cd[i]
        end
        return { list = list, middle = (lo + hi) / 2, r = norm(hi - lo) / 2, lo = lo, hi = hi, mean = sum / (3 * #list), tint = V(1, 1, 1) }
    end
    -- Shares them out: the largest tile in two, again and again. True: it is done.
    function s:share()
        local tiles = self.tiles
        if #tiles == 0 then
            if self.count == 0 then return true end
            local all = table.create(self.count, 0)
            for i = 1, self.count do all[i] = i end
            tiles[1] = tile(all)
            return false
        end
        local which, most = 0, 0
        for i, t in tiles do
            local size = #t.list * (0.3 + t.r / 20)
            if size > most then which, most = i, size end
        end
        local t = tiles[which]
        if #tiles >= #pool or (#t.list < 260 and t.r < 26) then
            for i, k in tiles do
                k.shape = pool[i]
                if #k.list > MOST then print("a tile of " .. #k.list .. " faces: too many") end
            end
            return true
        end
        local box = t.hi - t.lo
        local axis = if box.x >= box.y and box.x >= box.z then "x" elseif box.y >= box.z then "y" else "z"
        local sum = 0
        for _, i in t.list do sum += (fa[i] :: any)[axis] end
        local at = sum / #t.list
        local a, b = {}, {}
        for _, i in t.list do table.insert(if (fa[i] :: any)[axis] < at then a else b, i) end
        if #a == 0 or #b == 0 then
            a, b = {}, {}
            for k, i in t.list do table.insert(if k % 2 == 0 then a else b, i) end
        end
        tiles[which] = tile(a)
        table.insert(tiles, tile(b))
        return false
    end

    local function give(t, uvs) t.shape:change(t.corners, t.faces, { colors = t.colours, uv = uvs }) end
    -- The faces of a tile, all where they belong.
    local function whole(t)
        local c, k, f, uvs = {}, {}, {}, if ua then {} else nil
        for n, i in t.list do
            local at = 3 * n
            c[at - 2], c[at - 1], c[at] = u.out(fa[i]), u.out(fb[i]), u.out(fd[i])
            k[at - 2], k[at - 1], k[at] = ca[i], cb[i], cd[i]
            f[at - 2], f[at - 1], f[at] = at - 2, at - 1, at
            if uvs then uvs[at - 2], uvs[at - 1], uvs[at] = ua[i], ub[i], ud[i] end
        end
        t.corners, t.colours, t.faces, t.uvs = c, k, f, uvs
        t.still, t.moved = nil, nil
    end
    -- They go to the goggles, before any of it is seen: up to so many faces now. True: all of them are there. (The
    -- shapes are every world's: those of another are given anew.)
    function s:fill(budget)
        if pool.of ~= self then pool.of, self.filled = self, 0 end
        while self.filled < #self.tiles and budget > 0 do
            self.filled += 1
            local t = self.tiles[self.filled]
            whole(t)
            give(t, t.uvs)
            budget -= #t.list
            if not ua then t.corners, t.colours, t.faces = nil, nil, nil end
        end
        self.part = if #self.tiles > 0 then self.filled / #self.tiles else 1
        return self.filled >= #self.tiles
    end

    -- Its things, once for every flight (the goggles take all of them away in between). Not to be seen yet: they come up
    -- behind the front (wave.luau). edges: they are alight there.
    function s:put(edges)
        self.shown = false
        for _, t in self.tiles do
            t.thing = scene.add(t.shape, { place = { at = V(0, 0, 0) }, alpha = 0, material = material, rises = if edges then "edges" else true })
        end
    end
    function s:show(now)                          -- now: the front is on its way; and it is past it all
        if now and not self.shown then
            self.shown = true
            for _, t in self.tiles do t.thing.alpha = s.cover end
        end
    end
    function s:over() for _, t in self.tiles do t.thing.rises = false end end
    function s:alpha(a, near, far)                -- of those nearer than far to a place; the others as they are
        if not self.shown then return end
        for _, t in self.tiles do t.thing.alpha = if near and norm(t.middle - near) - t.r > far then s.cover else a end
    end

    -- Haze before what is far, and amber where the quad has just touched it. hot: 1 to 0, at a place.
    function s:light(eye, hot, where)
        for _, t in self.tiles do
            if t.thing then
                local k = u.haze(max(0, norm(t.middle - eye) - 0.3 * t.r))
                local m = t.mean
                local tint = V(1 - k + k * u.HAZE.x / max(0.08, m.x), 1 - k + k * u.HAZE.y / max(0.08, m.y), 1 - k + k * u.HAZE.z / max(0.08, m.z))
                if hot > 0 then
                    local h = hot * u.clamp(1.4 - max(0, norm(t.middle - where) - t.r * 0.7) / 9, 0, 0.85)
                    tint = u.lerp(tint, V(u.WARN.x / max(0.2, m.x), u.WARN.y / max(0.2, m.y), u.WARN.z / max(0.2, m.z)), h)
                end
                tint = vector.min(tint, V(3.9, 3.9, 3.9))
                if norm(tint - t.tint) > 0.012 then t.tint = tint; t.thing.tint = tint end
            end
        end
    end

    -- New places in the picture for every corner of what is there (water that runs), a third of the near ones in
    -- each picture. slow, fast: how far it has run, in the picture's own length.
    local turn = 0
    function s:run(eye, across, along, slow, fast)
        for i, t in self.tiles do
            if self.shown and (i + turn) % (if norm(t.middle - eye) - t.r < 60 then 3 else 9) == 0 then
                local from, uvs = t.still, t.moved
                if not from then
                    from, uvs = table.create(#t.uvs), table.create(#t.uvs)
                    for n, p in t.uvs do from[n] = V(p.y / across, p.x / along, p.z) end
                    t.still, t.moved = from, uvs
                end
                local a, b = V(0, slow, 0), V(0, fast, 0)
                for n, p in from do uvs[n] = p - (if p.z > 1.5 then b else a) end
                give(t, uvs)
            end
        end
        turn += 1
    end
    return s
end

return skin
