-- Coin Run: twenty coins about the field, taken in any order against the clock. The first one
-- taken starts it, the last one stops it.
--
-- The coins hang where the quad has flown: the first time at a place, flying round it sets them.
-- In a play area they are spread over it. Then they are kept, with the best time, for the next time
-- there. Down starts the run again; Down twice sets new coins.
--
-- In this file: the coins and where they go, how they are kept, how they look, and the rules, in this order.
local V = vector.create

local chip = assets.model("assets/chip.glb")        -- a coin: its face, six-sided,
local rim = assets.model("assets/rim.glb")          -- and the bar round it
local glow = assets.model("assets/glow.glb")
local light = assets.model("assets/light.glb")      -- a coin that is not among the nearest

local mode = {}

local COINS = 20
local TAKE = 3          -- metres: flying this near takes one
local READY = 3         -- all out: the clock can start this much later
local AGAIN = 8         -- seconds after a run: the next starts by itself
local NEW = 4           -- Down twice within this: new coins
local LOOK = 2          -- no room in the play area: looked for again after so long
local SOON = 6          -- seconds between two coins that count as one row
local LADDER = { 0, 2, 4, 7, 9, 12 }   -- and what they sound like: semitones
local KNOWN = 2         -- seconds from a take-off: by then the field's number is known, or never
local EDGE = 0.7        -- a coin nearer than this to the edge of another play area is not in it

-- ---- The coins

local APART, CLOSER, CLOSER_AFTER = 10, 6, 90       -- left where one flies: metres from each other, less after so many seconds
local HOME = 10                                     -- metres from the take-off, where the pilot stands
local HALF = 1                                      -- metres: half a coin with some room, over the lowest place and under the highest
local FLYING = 3                                    -- metres up: lower, none is left
local LEAST = 6                                     -- spread over an area: metres from one to another, up and down as well
local LOW, HIGH = 4, 14                             -- their heights where it has not been flown

local coin = {}                 -- where each is
local taken = {}                -- which are taken: taken[i] is true
local best_time = 0             -- the best with these coins; 0: none
local no_room = false           -- the play area had no place for them
local setting_at = nil          -- when the first was left
local live = false              -- they can be taken

local function full() return #coin == COINS end

local function left()
    local n = 0
    for i = 1, #coin do if not taken[i] then n += 1 end end
    return n
end

local function flat(a, b) return math.sqrt((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2) end

-- A height for a coin at x, y: clear of the ground there, and under the height limit.
local function height(x, y, h)
    local low = field.ground(V(x, y, 0)) + field.floor + HALF
    return math.max(low, math.min(h, math.max(low, field.top - HALF)))
end

-- Where it was flown, in squares of 8 m: the lowest and the highest there.
local flown = {}
local function square(p) return math.floor(p.x / 8) * 8192 + math.floor(p.y / 8) end
local function remember(p)
    local k, h = square(p), math.max(0, p.z)
    local was = flown[k]
    if not was then flown[k] = { h, h } return end
    was[1], was[2] = math.min(was[1], h), math.max(was[2], h)
end

-- How far p is inside of the play area's edge, at the nearest; less than 0: it is outside.
local function room(area, p)
    local inside, least = false, math.huge
    local a = area[#area]
    for _, b in area do
        if (a.y > p.y) ~= (b.y > p.y) and p.x < a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y) then inside = not inside end
        local dx, dy = b.x - a.x, b.y - a.y
        local k = ((p.x - a.x) * dx + (p.y - a.y) * dy) / math.max(dx * dx + dy * dy, 1e-9)
        k = math.max(0, math.min(1, k))
        least = math.min(least, (a.x + dx * k - p.x) ^ 2 + (a.y + dy * k - p.y) ^ 2)
        a = b
    end
    return if inside then math.sqrt(least) else -math.sqrt(least)
end

-- Places all over the play area, for coins to choose from. So many are tried in every picture: 0.2 s for all of them. They lie
-- as evenly as a grid's, so that a small corner with room is found too. Gives nil while it is not done; none: there is no room.
local FENCE = 2                                     -- metres from the edge of a play area: the goggles' own rule
local TRY, TRIES, WANT = 150, 2400, 400
local spots, tried = {}, 0
local shift_x, shift_y = 0, 0
local function look_for_spots()
    local area = field.area
    local x0, y0, x1, y1 = math.huge, math.huge, -math.huge, -math.huge
    for _, c in area do
        x0, y0, x1, y1 = math.min(x0, c.x), math.min(y0, c.y), math.max(x1, c.x), math.max(y1, c.y)
    end
    if tried == 0 then shift_x, shift_y = rng.unit(), rng.unit() end
    for _ = 1, TRY do
        tried += 1
        local p = V(x0 + (x1 - x0) * ((shift_x + tried * 0.7548776662) % 1), y0 + (y1 - y0) * ((shift_y + tried * 0.5698402910) % 1), 0)
        if flat(p, field.home) >= HOME and room(area, p) >= HALF + FENCE then table.insert(spots, p) end
        if #spots >= WANT then return spots end
    end
    return if tried >= TRIES then spots else nil
end

-- Whether every coin has m of room to each side in the field, or in the play area, as it is now.
local function all_inside(m)
    for _, c in coin do if not field.inside(c, m) then return false end end
    return true
end

-- ---- Kept for the next day: in saved.sets, the newest last, { place, from, best, coins } each. All of it is told from
-- field.place_at, so it fits wherever the next flight there counts from.

local SAME, SETS = 20, 20       -- taken off this near, metres: the same coins; and so many are kept
local here = nil                -- the field's number, once it is known

local function kept()
    local from = field.home - field.place_at
    for i, s in saved.sets or {} do
        if s.place == here and flat(s.from, from) <= SAME then return i, s end
    end
    return nil, nil
end

-- The coins, or their best time, are others now.
local function keep()
    if not here or not full() then return end
    local sets = saved.sets or {}
    local i = kept()
    if i then table.remove(sets, i) end
    local all = {}
    for k, c in coin do all[k] = c - field.place_at end
    table.insert(sets, { place = here, from = field.home - field.place_at, best = best_time, coins = all })
    while #sets > SETS do table.remove(sets, 1) end
    saved.sets = sets
end

-- ---- Setting them

-- All of them over the play area. Each is, of a few places, the one farthest from those that are out: all over the area, and
-- yet no pattern. Two in a picture, for the goggles have little time in each. True: they are out. False: no room. nil: not done.
local fresh = false             -- spread and not flown yet: the ones before are still what is kept
local from, out, goes = nil, {}, 0

local function heights()
    for i, p in from do
        local seen = flown[square(p)]
        from[i] = V(p.x, p.y, math.min(if seen then rng.range(seen[1], seen[2] + 4) else rng.range(LOW, HIGH), field.top - HALF))
    end
end

local function choose()
    local most, at = -1, nil
    for _ = 1, if #out == 0 then 1 else 40 do
        local c = from[rng.int(1, #from)]
        local along, away = math.huge, math.huge
        for _, o in out do
            along = math.min(along, flat(o, c))
            away = math.min(away, vector.magnitude(o - c))
        end
        -- (side by side rather than one over the other, as long as there is room for it)
        local worth = if away < LEAST then away * 0.1 else along
        if worth > most then most, at = worth, c end
    end
    at = V(at.x, at.y, height(at.x, at.y, at.z))
    for _, o in out do if vector.magnitude(o - at) < LEAST then return nil end end
    return at
end

local function stop_spreading()
    spots, tried = {}, 0
    from, out, goes = nil, {}, 0
end

local function spread()
    if not from then
        from = look_for_spots()
        if not from then return nil end
        if #from > 0 then heights() return nil end
        stop_spreading()
        no_room = true
        return false
    end
    for _ = 1, 2 do
        local at = choose()
        if at then
            table.insert(out, at)
        else
            goes += 1
            if goes < 3 then out = {} heights() return nil end
            stop_spreading()
            no_room = true
            return false
        end
    end
    if #out < COINS then return nil end
    coin, taken, fresh, no_room = out, {}, true, false
    stop_spreading()
    return true
end

-- One more where the quad is, if it is clear of the others, of the take-off and of the field's edge. True: one was left.
local function leave()
    if full() then return false end
    setting_at = setting_at or time.now
    local apart = if time.now - setting_at > CLOSER_AFTER then CLOSER else APART
    local p, out = drone.pos, flat(drone.pos, field.home)
    if out > field.radius or out < HOME or drone.height < FLYING then return false end
    for _, c in coin do if flat(c, p) < apart then return false end end
    table.insert(coin, V(p.x, p.y, height(p.x, p.y, drone.height + rng.range(0, 4))))
    if full() then keep() end
    return true
end

local function clear_coins()
    coin, taken = {}, {}
    stop_spreading()
    best_time, no_room, setting_at, fresh = 0, false, nil, false
end

-- ---- How they look

local BRIGHT = 5                        -- the nearest so many are coins, the others small lights
-- The colours of the theme, read in every picture: the pilot may choose another. And about one pixel of the picture, in radians.
local colours = hud.colors
local PIXEL = 1 / 814
local function mix(a, b, k) return a + (b - a) * k end

local faces, rims, glows, lights        -- crowds: one of each for a coin that is drawn so
-- What the goggles are told to lead to: a small thing in every coin that is there, not seen itself. The first is always in the
-- nearest coin, and has the arrow; the others are dots on the map.
local marks = {}

-- Card i of a crowd at p, turned to the quad, r to each side.
local function card(crowd, i, p, r, colour, alpha)
    local to = drone.pos - p
    local along = math.sqrt(to.x ^ 2 + to.y ^ 2)
    crowd:put(i, p, math.deg(math.atan2(to.x, to.y)), 2 * math.max(r, 0.01), math.deg(math.atan2(to.z, along)))
    crowd:paint(i, colour, alpha)
end

-- What was put up is gone: the goggles empty the scene before a flight and after it.
local function forget()
    faces, rims, glows, lights = nil, nil, nil, nil
    marks = {}
end

local function draw()
    if scene.count() == 0 then forget() end
    local NEXT, AFTER, TEXT = colours.next, colours.after, colours.text
    local OTHER = mix(NEXT, AFTER, 0.25)
    PIXEL = vector.magnitude(view.way(0.5, 0.5 + 10 / 1080) - view.way(0.5, 0.5)) / 10
    local near = {}
    for i, c in coin do
        if not taken[i] then table.insert(near, { i = i, at = c, d = vector.magnitude(c - drone.pos) }) end
    end
    table.sort(near, function(a, b) return a.d < b.d end)
    local setting = not full()
    faces, rims = faces or scene.many(chip, BRIGHT), rims or scene.many(rim, BRIGHT)
    glows, lights = glows or scene.many(glow, BRIGHT), lights or scene.many(light, COINS)
    for k = 1, COINS do
        local c = near[k]
        local bright = c and k <= BRIGHT and not setting
        if k <= BRIGHT then
            if bright then
                -- A six-sided chip, turning; never too small to be seen.
                local r = math.max(0.7, 9 * PIXEL * c.d)
                local colour = if k == 1 then NEXT else OTHER
                local facing = math.deg(time.now * 2 + c.i - 1) + 90
                faces:put(k, c.at, facing, 2 * r)
                faces:paint(k, colour)
                rims:put(k, c.at, facing, 2 * 1.15 * r)
                rims:paint(k, mix(colour, TEXT, 0.5))
                card(glows, k, c.at, 1.8 * r, colour, if k == 1 then 0.5 else 0.35)
            else
                faces:hide(k)
                rims:hide(k)
                glows:hide(k)
            end
        end
        if c and not bright then card(lights, k, c.at, 13 * PIXEL * c.d, AFTER, 1) else lights:hide(k) end
    end
    -- (while they are being left all are dots: nothing leads back to one)
    while #marks > #near do table.remove(marks):remove() end
    for k, c in near do
        local how = if k == 1 and not setting then true else "dot"
        if marks[k] then marks[k].pos = c.at else marks[k] = scene.add(chip, { place = { at = c.at }, size = 0.5, alpha = 0, target = how }) end
        if marks[k].target ~= how then marks[k].target = how end
    end
end

-- ---- The rules

local state = "ready"           -- with all the coins out: "ready" (the first taken starts the clock), "run", "done"
local t0, last = 0, 0           -- when the clock started; what the last run took
local ready_at, done_at = 0, 0
local down_at = -math.huge      -- Down, once
local look_at = -math.huge
local row, took_at = 1, -math.huge   -- coins taken one soon after another, and when the last was
local took_off = false          -- start() ran, and nothing since has said what starts over
local up_at = 0                 -- when it took off
local was                       -- where the quad was in the last picture

-- A time as it is read: 48.20, 1:07.45.
local function clock(s)
    s = math.floor(math.max(0, s) * 100 + 0.5) / 100   -- (first, so that 59.999 is not read as 60.00)
    local m = math.floor(s / 60)
    if m > 0 then return string.format("%d:%05.2f", m, s - m * 60) end
    return string.format("%.2f", s)
end

-- What is read. On the ground the same is read as in the air: before the first flight too.
local function say()
    local title, sub, how
    if not full() and field.bounded then
        title = "COIN RUN"
        if no_room then
            sub, how = "THE PLAY AREA IS TOO SMALL FOR THIS", "warn"
        else
            sub = string.format("TAKE OFF: %d COINS IN THE PLAY AREA", COINS)
        end
    elseif not full() then
        title = string.format("COINS OUT %d OF %d", #coin, COINS)
        sub = "FLY ROUND THE FIELD: THEY ARE LEFT WHERE YOU FLY"
    else
        local top = if best_time > 0 then "   BEST " .. clock(best_time) else ""
        if state == "done" then
            title = "TIME " .. clock(last)
            sub = string.format("ALL %d COINS%s", COINS, top)
        elseif state == "run" then
            title = clock(time.now - t0)
            sub = string.format("%d OF %d COINS%s", COINS - left(), COINS, top)
        else
            title = COINS .. " COINS"
            sub = "THE FIRST STARTS THE CLOCK" .. top
        end
    end
    hud.title(title)
    hud.sub(sub, how or "important")   -- (the coins are where they are: no line of the goggles' own over it)
    hud.ready(title, sub, how)
end

-- The best time is the coins', and kept with them: the card shows that one.
local function show_best()
    best.clear()
    if best_time > 0 then best.submit(best_time) end
end

-- The run from its start: every coin is there again, and the first taken starts the clock.
local function from_the_start()
    took_off = false
    taken = {}
    state, ready_at = "ready", time.now or 0
end

-- New coins: the ones there are go, and their best time with them.
local function new_coins()
    clear_coins()
    show_best()
    last, down_at, look_at = 0, -math.huge, -math.huge
    from_the_start()
end

-- The last one is out.
local function all_out()
    from_the_start()
    ready_at = time.now + READY
    hud.flash(COINS .. " COINS OUT: GO", "good")
    sound.play("go")
end

-- One was taken. The first starts the clock, the last stops it.
local function take(i)
    taken[i] = true
    hud.streaks(1.5)
    if fresh then fresh = false keep() end   -- (flown: they are the ones to keep now)
    if state == "ready" then state, t0 = "run", time.now end
    if left() > 0 then
        -- One soon after another rings higher, up to an octave.
        row = if time.now - took_at < SOON then math.min(row + 1, #LADDER) else 1
        took_at = time.now
        sound.play("point", { pitch = LADDER[row] })
        return
    end
    state, done_at = "done", time.now
    last = time.now - t0
    sound.play(if best_time > 0 and last < best_time then "best" else "done")
    if best_time <= 0 or last < best_time then
        best_time = last
        keep()
        show_best()
        hud.flash("BEST TIME " .. clock(last), "good")
    else
        hud.flash("TIME " .. clock(last), "bad")
    end
end

-- How far p is from the way flown since the last picture, from a to b, at its nearest.
local function off_way(a, b, p)
    local d = b - a
    local l = vector.dot(d, d)
    local k = if l > 1e-9 then math.max(0, math.min(1, vector.dot(p - a, d) / l)) else 0
    return vector.magnitude(a + d * k - p)
end

-- The goggles call this at a take-off, and before restart, again and field_changed. What was put up is
-- gone; the coins are not. What starts over is said in each of those three, and for a take-off in update.
function mode.start()
    forget()
    was = nil
    took_off, up_at = true, time.now
end

-- The field's number is known, soon after the take-off: the coins kept for here are out, unless others are set by now.
local function arrive()
    here = field.place
    if full() and not fresh then keep() return end
    local _, s = kept()
    if not s or #s.coins ~= COINS then return end
    clear_coins()
    for i, c in s.coins do coin[i] = c + field.place_at end
    best_time = s.best
    -- (the play area may be another by now)
    if field.bounded and not all_inside(EDGE) then clear_coins() end
    show_best()
    from_the_start()
end

function mode.update(dt)
    if took_off then from_the_start() end   -- a take-off: the run from its start
    if field.place ~= here then arrive() end
    remember(drone.pos)
    if not full() then
        if field.bounded then
            -- In a play area: all of them over it, at once. No room for them: looked for again now and then.
            -- (not before it is known whether some are kept for here)
            if time.now >= look_at and (here or time.now - up_at > KNOWN) then
                local out = spread()
                if out then all_out() elseif out == false then look_at = time.now + LOOK end
            end
        elseif leave() and full() then
            -- Without one: left where the quad flies, one by one, each clear of the others.
            all_out()
        end
    elseif state == "done" and time.now - done_at > AGAIN then
        from_the_start()
    end
    live = full() and state ~= "done" and time.now >= ready_at
    if live then
        for i, c in coin do
            if not taken[i] and off_way(was or drone.pos, drone.pos, c) <= TAKE then take(i) end
        end
    end
    was = drone.pos
end

function mode.show()
    draw()
    say()
end

-- On the ground, before a flight and after it: the coins there are, to be seen from where the quad stands.
function mode.ground()
    draw()
    say()
end

-- Landed in the middle of a run: it does not count. The coins stay.
function mode.land()
    if state == "run" then from_the_start() end
    say()
end

-- Down: the run from its start. Once more within 4 s: new coins.
local function down()
    if full() and time.now >= down_at and time.now - down_at < NEW then
        new_coins()
        hud.flash("NEW COINS", "good")
        return
    end
    if full() then
        hud.flash("ONCE MORE: NEW COINS", "bad")
        down_at = time.now
    end
    from_the_start()
end

function mode.restart()
    down()
    say()
end

-- The pilot's button. In a play area new coins are out at once. Without one it takes a flight
-- round the field to set them, so it is asked for twice, as with Down.
function mode.again()
    hud.flash("", "bad")   -- (the goggles' own PLACED AGAIN is not so here)
    if field.bounded then
        new_coins()
        hud.flash("NEW COINS", "good")
    else
        down()
    end
    say()
end

-- The play area is another, or there is none any more. The coins there are stay if they are all
-- out and all in it, and a run that is on goes on; else there are new ones.
-- (Called too when the field's number is known: that is for the next picture, arrive().)
function mode.field_changed()
    if field.place ~= here then return end
    local stay
    if field.bounded then
        stay = full() and all_inside(EDGE)
    else
        stay = full() or #coin == 0
    end
    took_off = false
    if not stay then new_coins() end
    show_best()
    say()
end

show_best()
say()
return mode
