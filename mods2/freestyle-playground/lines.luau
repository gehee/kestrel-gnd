-- A structure in the field, and the lines flown at it: so many openings, one after the other, each the way it is asked.
-- What there is to fly is in structures.luau. Nothing of it is solid: a line is through its openings or it is not one.
local spots = require("spots")
local height = require("height")
local structures = require("structures")
local V = vector.create
local lines = {}

local HOME, APART = 30, 10                     -- metres of room to the take-off, and between it and the next station

-- What does not change: which way is right and up in each opening, seen along the way out of it.
for _, d in structures do
    for _, g in d.gates do
        g.flat = math.abs(g.out.z) > 0.9
        g.right = if g.flat then V(1, 0, 0) else vector.normalize(vector.cross(g.out, V(0, 0, 1)))
        g.up = vector.cross(g.right, g.out)
    end
end

-- on: what it tells: line(station, line, off), step(), lost(line). margin: so far past an opening's edge still counts.
function lines.new(def, margin, on)
    local s = {
        def = def, name = def.name, wide = def.wide, placed = false, tries = 0,
        pos = nil, ground = 0, facing = 0,     -- pos: its middle, at the height its own metres count from
        near = false, near_at = -math.huge, away = math.huge, line = nil, step = 0,    -- the line that is being flown, and so many of its openings are behind
        lit_at = -math.huge,
    }
    local place_at = -math.huge
    local state = {}                           -- of each line: n, sign, last, begun, off, seen
    local ahead, right = nil, nil

    local function stop()
        for i in def.lines do state[i] = { n = 0, sign = 1, last = 0, begun = 0, off = 0, seen = 0 } end
        s.line, s.step = nil, 0
    end
    stop()

    local function stand(at)
        local rise, lift = spots.rise(at), height.lift()
        s.ground = rise
        s.pos = V(at.x, at.y, lift + math.max(0, math.min(rise, field.top - def.high - lift)))
        stop()
    end

    local function place(taken)
        if field.top < def.high then s.tries += 1 return end
        local at = spots.site(def.wide, HOME + def.wide, APART, taken)
        s.tries += 1
        if not at then return end
        -- Its openings are across the line from the take-off: neither way through them is at the pilot.
        s.facing = spots.way(field.home, at) + (if def.turned then 0 else 90)
        ahead, right = spots.along(s.facing), spots.along(s.facing + 90)
        stand(at)
        s.placed = true
    end

    -- Another height was chosen: it stands there now. A line begun is over.
    function s.raise() if s.placed then stand(s.pos) end end

    -- A place in the world, in the structure's own metres; and back, and a direction back.
    local function inside(p)
        local d = p - s.pos
        return V(vector.dot(d, right), vector.dot(d, ahead), d.z)
    end
    function s.world(p) return s.pos + s.turn(p) end
    function s.turn(d) return right * d.x + ahead * d.y + V(0, 0, d.z) end

    -- Was opening g flown through from a to b? Which way (1: as its out says), how far off its middle (0 to 1), and when (0 to 1).
    local function through(g, a, b)
        local da, db = vector.dot(a - g.at, g.out), vector.dot(b - g.at, g.out)
        if (da < 0) == (db < 0) or da == db then return nil end
        local k = da / (da - db)
        local p = a + (b - a) * k - g.at
        local x, y = math.abs(vector.dot(p, g.right)), math.abs(vector.dot(p, g.up))
        local off = if g.r then math.sqrt(x * x + y * y) / (g.r + margin) else math.max(x / (g.w / 2 + margin), y / (g.h / 2 + margin))
        if off > 1 then return nil end
        return if db > da then 1 else -1, off, k
    end

    local function asked(step, st, gate, dir)
        if not table.find(step.gates, gate) or (step.other and gate == st.last) then return false end
        return step.way == 0 or dir == step.way * (if step.same then st.sign else 1)
    end

    -- Opening i was flown through.
    local function passed(i, dir, off, at)
        for n, l in def.lines do
            local st = state[n]
            local function count(first)
                if first then st.n, st.sign, st.begun, st.off, st.seen = 0, dir, at, 0, 0 end
                st.n += 1
                st.last = i
                if not def.gates[i].hidden then st.off += off st.seen += 1 end
                if not first then on.step() end
            end
            if st.n > 0 and asked(l.steps[st.n + 1], st, i, dir) then
                count(false)
                if st.n == #l.steps then
                    s.lit_at = at
                    local off = st.off / math.max(1, st.seen)
                    st.n = 0
                    on.line(s, l, off)
                    -- (a loop closed is the next one begun)
                    if #l.steps == 3 and l.steps[1].gates[1] == l.steps[3].gates[1] and asked(l.steps[1], st, i, dir) then count(true) end
                end
            elseif asked(l.steps[1], { last = 0, sign = 1 }, i, dir) then
                count(true)
            end
        end
    end

    -- Each picture: the quad flew from a to b. (It is looked for once the tower stands: that comes first.)
    function s.fly(a, b, dt, taken)
        if field.far then return end
        if not s.placed and #taken > 0 and time.now >= place_at then
            place_at = time.now + 2
            place(taken)
        end
        if not s.placed then return end
        local d = b - s.pos
        s.away = math.sqrt(d.x ^ 2 + d.y ^ 2)
        local near = s.away < def.wide + 22 and d.z > -8 and d.z < def.high + 20
        if near and not s.near then s.near_at = time.now end
        s.near = near
        if not s.near and not s.line then return end
        for n, l in def.lines do
            local st = state[n]
            if st.n > 0 and time.now - st.begun > l.within then
                if st.n > 1 then on.lost(l) end
                st.n = 0
            end
        end
        local p, q = inside(a), inside(b)
        local met = {}
        for i, g in def.gates do
            local dir, off, k = through(g, p, q)
            if dir then table.insert(met, { i, dir, off, k }) end
        end
        table.sort(met, function(x, y) return x[4] < y[4] end)
        for _, m in met do passed(m[1], m[2], m[3], time.now - dt * (1 - m[4])) end
        s.line, s.step = nil, 0
        for n, l in def.lines do
            if state[n].n > s.step then s.line, s.step = l, state[n].n end
        end
        s.last, s.sign = 0, 1
        for n, l in def.lines do if l == s.line then s.last, s.sign = state[n].last, state[n].sign end end
    end

    -- Is opening i the next one of the line that is flown? And with none begun: does a line begin there?
    function s.next(i)
        if s.line then
            local step = s.line.steps[s.step + 1]
            return table.find(step.gates, i) ~= nil and not (step.other and i == s.last)
        end
        for _, l in def.lines do if table.find(l.steps[1].gates, i) then return true end end
        return false
    end

    function s.where() return s.pos end
    return s
end

return lines
