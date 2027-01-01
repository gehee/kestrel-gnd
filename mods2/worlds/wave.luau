-- How a world comes up: it waits, a small sign in its place, until the pilot looks at it from near enough. Then a front
-- goes over it from the left to the right and away, its foremost edge alight (scene.front); what it reaches rises the last metres into
-- its place, and close to the quad it fills in more slowly. Until the world is there where the quad is nothing is hit.
-- Axes as in util.luau: x north, y east, z down.
local u = require("util")
local V = vector.create
local dot, norm = vector.dot, vector.magnitude
local max, min, sin = math.max, math.min, math.sin

local wave = {}
local NEAR_LEAST, NEAR_MOST, AWAY = 30, 60, 1.3   -- so near to its side it may start; and so much farther it waits anew
local IN_VIEW, OUT_OF_VIEW, HOLD = 0.6, 0.45, 0.4 -- so much of it in the picture, for so long
local MADE_READY = 1.0                            -- the goggles have its rock and its lines ready by then
local CLOSE, CLOSE_HOLD, MOST_WAIT = 6, 1.0, 20   -- in it, or beside it: after this; never turned to: after that
local LASTS, FILL = 7.0, 2.5                      -- from its first edge to its last; and to fill in near the quad
local BY, FREE = 8, 25                            -- nearer than this it takes all of that, farther than this none

local sign = assets.model("assets/sign.glb")

local function ease(x) return if x <= 0 then 0 elseif x >= 1 then 1 else x * x * (3 - 2 * x) end

-- A world is up: all of it within r of c along the ground, from z_low down there to z_high.
function wave.new(c, r, z_low, z_high)
    local w = { state = "waiting", c = V(c.x, c.y, (z_low + z_high) / 2), r = max(r, 1), low = z_low, high = z_high, put = time.now,
        soft = u.clamp(r * 0.22, 4, 13), rise = 0, at = 0, slow = 0, quad = V(0, 0, 0) }
    w.rise = min(w.soft * 0.35, 3.5)
    w.speed = (2 * w.r + (z_low - z_high) + w.soft) / LASTS
    w.slow = FILL * w.speed
    local near, since, close_since = false, nil, nil

    -- Its middle, and eight places near its rim, high and low: how much of it is in the picture.
    local function in_view()
        local n = if view.sees(u.out(w.c)) then 4 else 0
        for i = 0, 15 do
            local p = w.c + u.along(i // 2 * math.pi / 4) * (0.8 * w.r)
            if view.sees(u.out(V(p.x, p.y, if i % 2 == 1 then z_low else z_low + (z_high - z_low) * 0.6))) then n += 1 end
        end
        return n / 20
    end
    local function start(inside)
        local on = if inside then u.back(drone.forward) else w.c - w.quad
        on = V(on.x, on.y, 0)
        if norm(on) < 0.2 then
            local v = u.back(drone.vel)
            on = if u.hypot(v.x, v.y) > 1 then V(v.x, v.y, 0) else V(1, 0, 0)
        end
        on = u.unit(on)
        w.n = u.unit(V(-on.y, on.x, 0) * 0.8 + on * 0.6)
        w.o = w.c - w.n * w.r
        w.t0 = time.now
        w.state = "running"
    end
    -- In every picture; quad: where it is.
    function w:step(quad)
        local t = time.now
        self.quad = quad
        if self.state == "running" then
            self.at = (t - self.t0) * self.speed
            if t - self.t0 > LASTS + FILL + self.soft / self.speed then
                self.state = "over"
                scene.front(nil)
            else
                scene.front({ from = u.out(self.o), way = u.out(self.n), at = self.at, speed = self.speed, foot = -self.low, lean = 1,
                    soft = self.soft, slow = self.slow, near = BY, free = FREE, rise = self.rise, light = hud.colors.next })
            end
        end
        if self.state ~= "waiting" then
            if self.mark then self.mark:remove(); self.mark = nil end
            return
        end
        local off = u.hypot(quad.x - self.c.x, quad.y - self.c.y) - self.r
        local close = off < CLOSE
        close_since = if close then close_since or t else nil
        near = off < u.clamp(0.9 * self.r, NEAR_LEAST, NEAR_MOST) * (if near then AWAY else 1)
        local seen = if near then in_view() else 0
        if seen < OUT_OF_VIEW then since = nil elseif seen >= IN_VIEW then since = since or t end
        if (t - self.put >= MADE_READY and since and t - since >= HOLD) or (close and t - close_since >= CLOSE_HOLD) or t - self.put >= MOST_WAIT then start(close); return end
        -- The sign: it beats slowly, and is as large from everywhere.
        if not self.mark then self.mark = scene.add(sign, { place = { at = u.out(self.c) }, size = 1, target = true, faces_you = true, tint = hud.colors.next }) end
        self.mark.size = max(0.5, norm(quad - self.c) * (0.036 + 0.004 * sin(t * 3)))
    end

    -- While it waits: what the pilot is to do for it.
    function w:words()
        if self.state ~= "waiting" then return nil end
        return if near then "TURN TO THE MARKER: IT COMES UP THERE" else "FLY TO THE MARKER: IT COMES UP THERE"
    end

    -- Where along its way the front comes to a place, m: it is behind the front by at - key.
    function w:key(p) return dot(p - self.o, self.n) + self.low - p.z end
    function w:slope(p) return self.soft + self.slow * u.clamp((FREE - norm(p - self.quad)) / (FREE - BY), 0, 1) end
    function w:seen(p)                            -- 0: nothing of it, 1: all there
        if self.state == "waiting" then return 0 elseif self.state == "over" then return 1 end
        return ease((self.at - self:key(p)) / self:slope(p))
    end
    function w:there(p) return self.state == "over" or (self.state == "running" and self:seen(p) >= 1) end
    return w
end

return wave
