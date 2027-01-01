-- Who flies along: the best lap flown of this course, again beside this one, as it was (BEST) and so much faster
-- (RABBIT). The script keeps the quad's way through each lap itself, and the best one for the next time (kept.luau).
local look = require("look")
local kept = require("kept")
local V = vector.create

local quad = assets.model("assets/quad.glb")
local trail = assets.model("assets/trail.glb")
local halo = assets.picture("assets/halo.png")
local ring = assets.picture("assets/best.png")

local EVERY = 0.1                                          -- seconds between two places kept
local NEAR = 25                                            -- metres: farther from the best lap's line there is no gap to it
local GONE, FULL = 2.5, 5                                  -- metres: nearer than the first it is not there, whole from the second
local TAIL = 11                                            -- pieces of its trail, over the last second

local mates = {}
local race = { places = {} }                               -- the course flown and how it stands: { places, time, in_lap }
local path, best, bestTime                                 -- the lap being flown and the best one: { t = {}, p = {} }
local gates, from, fresh                                   -- the course; its first gate when the best lap was flown; not kept yet
local ended                                                -- a lap that has just been done: its time
local began = false                                        -- a lap began since the last picture
local alongAt, near = nil, 1                               -- the best lap's time where it is nearest to the quad
local before                                               -- where the quad was in the last picture
local up = {}                                              -- what there is of each of them
local dot                                                  -- the ring

function mates.lost()
    up, dot = {}, nil
end

-- The best lap is kept: after a flight, not at the line, where there is no time to lose.
function mates.keep()
    if fresh and gates then kept.put(gates, best, bestTime, from) end
    fresh = false
end

function mates.other(places)                               -- another course: its best lap, if there is one
    mates.keep()
    path, best, bestTime, ended, alongAt, near = nil, nil, nil, nil, nil, 1
    gates = kept.course(places)
    if gates then best, bestTime = kept.get(gates, places[1].pos) end
end

function mates.look(now) race = now end
-- The best lap there is of it, and its time.
function mates.best() return best, bestTime end

function mates.lap(seconds) ended = seconds end
function mates.start() began = true end

local function keep(p, t, at)
    table.insert(p.t, t)
    table.insert(p.p, at)
end

-- Where the best lap was, so many seconds into it; nil: it is over the line.
local function best_at(t)
    local n = #best.t
    if n < 2 or t > best.t[n] then return nil end
    local lo, hi = 1, n
    while hi - lo > 1 do
        local m = (lo + hi) // 2
        if best.t[m] <= t then lo = m else hi = m end
    end
    local a, b = best.t[lo], best.t[hi]
    return look.mix(best.p[lo], best.p[hi], if b > a then math.clamp((t - a) / (b - a), 0, 1) else 0)
end

-- The best lap's line may cross itself: looked for a little before and after where the quad was on it, and once
-- that is lost, in the ten seconds each way.
local function find(p)
    local n = #best.p
    local back, on = if alongAt then 5 else 100, if alongAt then 30 else 100
    local least, found = NEAR * NEAR, nil
    for i = math.max(1, near - back), math.min(n - 1, near + on) do
        local a = best.p[i]
        local d = best.p[i + 1] - a
        local l = vector.dot(d, d)
        local f = if l > 1e-9 then math.clamp(vector.dot(p - a, d) / l, 0, 1) else 0
        local o = a + d * f - p
        local m = vector.dot(o, o)
        if m < least then
            least = m
            found = best.t[i] + (best.t[i + 1] - best.t[i]) * f
            near = i
        end
    end
    alongAt = found
end

-- The way flown, in every picture: after what the goggles told of gates and laps.
function mates.fly(dt)
    local here, t = drone.pos, race.time
    if began then
        -- Over the line somewhere between the last picture and this one.
        local line = if before and t and dt > 0 then look.mix(before, here, math.clamp(1 - t / dt, 0, 1)) else here
        if ended and path and (not bestTime or ended < bestTime) then
            keep(path, ended, line)
            best, bestTime = path, ended
            from, fresh = race.places[1].pos, true
        end
        path = { t = { 0 }, p = { line } }
        alongAt, near = nil, 1
    end
    began, ended = false, nil
    if not race.in_lap then path, alongAt, near = nil, nil, 1 end   -- (sent back to gate 1)
    if path and t and t - path.t[#path.t] >= EVERY then keep(path, t, here) end
    if best and path then find(here) end
    before = here
end

local function gone(name)
    local m = up[name]
    if not m then return end
    m.quad:remove()
    m.halo:remove()
    m.trail:remove()
    up[name] = nil
end

local function mate(name, faster, colour, colours, eye)
    local k = 1 + faster
    local t = if best and race.time then race.time * k else nil
    local p = if t then best_at(t) else nil
    local d = if p then vector.magnitude(p - eye) else 0
    local alpha = math.min(1, (d - GONE) / (FULL - GONE))
    if not p or alpha <= 0 then gone(name) return end
    local m = up[name]
    if not m then
        m = { quad = scene.add(quad, { place = { at = p } }), halo = scene.add(halo, { place = { at = p }, faces_you = true }),
              trail = scene.many(trail, TAIL) }
        up[name] = m
    end

    -- How it moved, over a third of a second each way; and from that how it leaned: its thrust along what moved
    -- it, held it up and pushed it through the air.
    local h, over = 0.3, best.t[#best.t]
    local v, a = V(0, 0, 0), V(0, 0, 0)
    if over >= 2 * h then
        local at = math.clamp(t, h, over - h)
        local p0, p1, p2 = best_at(at - h), best_at(at), best_at(at + h)
        v = (p2 - p0) * (k / (2 * h))
        a = (p0 + p2 - p1 * 2) * (k * k / (h * h))
    end
    local lift = a + v * 0.43 + V(0, 0, 9.81)
    local tilt, most = math.sqrt(lift.x * lift.x + lift.y * lift.y), 2.5 * math.max(4, lift.z)
    local lean = if tilt > most then most / tilt else 1
    lift = vector.normalize(V(lift.x * lean, lift.y * lean, math.max(lift.z, 4)))
    local nose = V(v.x, v.y, 0)
    if vector.magnitude(nose) < 0.5 then nose = V(0, 1, 0) end
    nose = vector.normalize(nose - lift * vector.dot(nose, lift))
    m.quad.facing, m.quad.pitch, m.quad.roll = look.turned(nose, lift)

    -- Larger than life, and far off never smaller than can be seen.
    local r = math.max(0.35, 15 * d / look.LENS)
    m.quad.pos, m.quad.size, m.quad.tint, m.quad.alpha = p, r * look.side(quad), look.mix(colour, colours.text, 0.25), alpha
    m.halo.pos, m.halo.size, m.halo.tint, m.halo.alpha = p, 4.4 * r, colour, 0.3 * alpha

    -- Its trail: the second behind it.
    m.trail.tint = colour
    local last = p
    for i = 1, TAIL do
        local s = t - i * 0.09 * k
        local q = if s >= 0 then best_at(s) else nil
        local long = if q and last then vector.magnitude(last - q) else 0
        if q and long > 0.05 then
            local facing, pitch = look.way(last - q)
            m.trail:put(i, (last + q) * 0.5, facing, long, pitch)
            m.trail:paint(i, nil, 0.7 * (1 - (i - 0.5) / (TAIL + 1)) * alpha)
        else
            m.trail:hide(i)
        end
        last = q
    end

    -- Its name, and the gap to it: less than nothing is ahead of it.
    local text, c = name, colour
    if alongAt then
        local gap = race.time - alongAt / k
        text = string.format("%s %+.1f", name, gap)
        c = if gap <= 0 then colours.next else colours.warn
    end
    m.quad.label, m.quad.label_tint, m.quad.label_size = if alpha > 0.3 then text else nil, c, 24
end

-- ghost, rabbit: as the options have them; rabbit is how much faster (0: none).
function mates.show(ghost, rabbit, colours, eye)
    if rabbit > 0 then mate("RABBIT", rabbit, colours.after, colours, eye) else gone("RABBIT") end
    if ghost then mate("BEST", 0, colours.text, colours, eye) else gone("BEST") end
    -- With no ghost beside the pilot, a ring the size of a quad says where the best lap is.
    local p = if not ghost and best and race.time then best_at(race.time) else nil
    local d = if p then vector.magnitude(p - eye) else 0
    if d > 3 then
        dot = dot or scene.add(ring, { place = { at = p }, faces_you = true })
        dot.pos, dot.size, dot.tint = p, 1.8 * math.max(1, d / 60), colours.text
    elseif dot then
        dot:remove()
        dot = nil
    end
end

function mates.none()
    gone("RABBIT")
    gone("BEST")
    if dot then dot:remove() dot = nil end
end

return mates
