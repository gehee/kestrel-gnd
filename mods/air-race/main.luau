-- Air Race: twelve gates in the air, each to be flown through as the drawing in it shows - level,
-- banked 45 or 90 degrees, upside down or backward. A gate gives the points that stand over it,
-- fewer the farther off the quad was held as it went through. One flown by, or not flown to in
-- time, is missed. After the twelfth the race is summed up, and the next starts by itself.
--
-- Three levels (the panel's Race Level), a best for each: EASY has level gates and 45 degrees,
-- MEDIUM 90 degrees too, HARD upside down and backward as well.
local mode = {}

local GATES = 12        -- in a race
local AHEAD = 3         -- up at a time
local AGAIN = 8         -- seconds from a race's end to the next
local LOOK = 2          -- no room for the gates: looked for again after so long
local LATE = 30         -- a gate not flown to for so long is missed

-- What a gate may ask for, and what it gives when flown so.
local POINTS = { level = 100, bank45 = 150, bank90 = 250, upside_down = 400, backward = 400 }
-- These want an easy one before them and after.
local HARD = { bank90 = true, upside_down = true, backward = true }
-- As it stands over a gate, and on the second line: "LEVEL", "LEFT 45°".
local WORDS = { level = "LEVEL", left = "LEFT", right = "RIGHT", upside_down = "UPSIDE DOWN", backward = "BACKWARD" }

-- Held this near to what the gate asks, in degrees: all of its points. This far off: none, and
-- evenly fewer in between. Backward the gate is out of sight by then, and more is allowed.
local FULL, NONE = 10, 45
local FULL_BACKWARD, NONE_BACKWARD = 20, 60

-- A level: what its twelve gates ask for, and the seconds of flying from one gate to the next
-- (more to or from a hard one).
local LEVELS = {
    { name = "EASY",   gap = 8.0, gap_more = 0, asks = { { "level", 4 }, { "bank45", 8 } } },                                                            -- 1600 points
    { name = "MEDIUM", gap = 6.5, gap_more = 1, asks = { { "level", 3 }, { "bank45", 5 }, { "bank90", 4 } } },                                           -- 2050
    { name = "HARD",   gap = 5.5, gap_more = 2, asks = { { "level", 2 }, { "bank45", 5 }, { "bank90", 3 }, { "upside_down", 1 }, { "backward", 1 } } },  -- 2500
}

local level = LEVELS[1]
local spread = 1            -- how far apart the gates are, times the level's own (its page's Gate Distance: settings.race_gap, percent)
local state = "ready"       -- "ready": no gates up yet; "run"; "over": all twelve done with
local flying = false
local gates, columns = nil, nil
local plan = {}             -- this race's twelve moves, in order
local done, through = 0, 0  -- gates done with; and of those, flown through
local score, could = 0, 0   -- the points won; and what the gates done with could have given
local before = 0            -- the level's best when the race began
local t0, t1 = -1, -1       -- when the first gate was done with, and the last
local over_at, look_at = 0, -math.huge
local counted = 0           -- seconds to the next race, as counted down last

-- The same moves every race, so that every race is worth as much, in an order of its own: the
-- first one level, and never two hard ones in a row - after one there is height, or the way
-- ahead, to win back.
local function new_order()
    table.clear(plan)
    for _, ask in level.asks do
        for _ = 1, ask[2] do table.insert(plan, ask[1]) end
    end
    local ok
    repeat
        rng.shuffle(plan, 2)
        ok = true
        for i = 2, GATES do
            if HARD[plan[i]] and HARD[plan[i - 1]] then ok = false break end
        end
    until ok
end

-- "1:02.34" or "12.34"
local function clock(s)
    s = math.max(0, s)
    local m = math.floor(s / 60)
    if m > 0 then return string.format("%d:%05.2f", m, s - m * 60) end
    return string.format("%.2f", s)
end

-- How the race went: while it is over, and after landing.
local function summary(next_in)
    hud.title(string.format("SCORE %d OF %d", score, could))
    local s = string.format("%s   %d OF %d GATES", level.name, through, GATES)
    if done == GATES then s ..= "   TIME " .. clock(t1 - t0) end
    if score > before and before > 0 then
        s ..= "   NEW BEST"
    else
        s ..= string.format("   BEST %d", best.of(level.name) or 0)
    end
    if next_in then s ..= string.format("   NEXT IN %.0f", math.max(0, math.ceil(over_at + AGAIN - time.now))) end
    hud.sub(s, "important")
end

-- On the ground: which level it is. (hud.ready is what is read before a flight; the title and the
-- line under it, in the summary's place after a landing with nothing flown.)
local function ready()
    local title, sub = "AIR RACE: " .. level.name, string.format("TAKE OFF: %d GATES, EACH FLOWN AS IT SHOWS", GATES)
    hud.ready(title, sub)
    if not flying then
        hud.title(title)
        hud.sub(sub)
    end
end

local function show()
    if state == "over" then
        summary(true)
        return
    end
    hud.title("SCORE " .. score)
    if gates.count > 0 then
        hud.sub(string.format("%s   GATE %d OF %d   %s   %d POINTS", level.name, done + 1, GATES, gates:words(1), gates:points(1)), "important")
    else
        -- (the goggles' own line has the place, if it is that: too far out, or no room in the play area)
        hud.sub("LOOKING FOR ROOM")
    end
end

-- A race from its start: nothing up, nothing won, the moves in a new order.
local function new_race()
    state = "ready"
    done, through, score, could = 0, 0, 0, 0
    before = best.of(level.name) or 0
    t0, t1 = -1, -1
    look_at, counted = -math.huge, 0
    new_order()
    if gates and not gates.gone then    -- (on the ground before the first flight there are none)
        gates.gap, gates.gap_more = level.gap, level.gap_more
        gates:course(plan)
        columns:clear()
    end
end

function mode.start()
    world.streaks(0)        -- (the gates have their own, for a gate that gave something)
    gates = world.add("attitude_gates", {
        ahead = AHEAD, due = LATE, spread = spread, points = POINTS, words = WORDS,
        full = FULL, full_backward = FULL_BACKWARD,     -- (held so near, a gate lights up)
    })
    -- How the race went, a column for each gate: as high as its points, filled by what it gave.
    columns = world.add("columns", { places = GATES, full = POINTS.backward })
    new_race()
    if flying then show() else ready() end
end

function mode.update(dt)
    flying = true
    if state == "over" then
        local left = math.ceil(over_at + AGAIN - time.now)
        if left >= 1 and left <= 3 and left ~= counted then
            counted = left
            sound.play("count")
        end
        if time.now - over_at > AGAIN then new_race() end
    end
    if state == "ready" and not field.far and time.now >= look_at then
        if gates:lay() then
            state = "run"
            if done == 0 then sound.play("go") end
        else
            look_at = time.now + LOOK
        end
    end
end

-- What a gate that could give `most` gives, flown so many degrees off what it asks: in fives.
local function points_for(most, off, full, none)
    local k = (none - math.abs(off)) / (none - full)
    if not (k > 0) then return 0 end
    if k >= 1 then return most end
    return math.round(most * k / 5) * 5
end

-- The first gate is done with, and was not flown through.
local function missed()
    local most = gates:points(1)
    could += most
    done += 1
    if t0 < 0 then t0 = time.now end
    t1 = time.now
    gates:miss()
    sound.play("miss")
    columns:add(0, most)
end

-- A gate is done with: the next ones, or that was the race.
local function carry_on()
    gates.due = LATE
    if done >= GATES then
        state = "over"
        over_at = time.now
        sound.play(if before > 0 and score > before then "best" else "done")
        gates:take_down()
        columns:show(1)
    else
        gates:grow()
        if gates.count == 0 then            -- no room for another from here: laid anew, from where the quad is
            state = "ready"
            look_at = time.now
        end
    end
end

-- Through gate i: the first, or the one after it - then the first was missed. off: how many
-- degrees from what the gate asks, less than 0 short of it; held: the angle itself, right side
-- down or the nose to the right more than 0 (nil: it was not held in any such way, flying
-- backwards through a bank); at: when.
function mode.pass(thing, i, off, held, at)
    if i > 1 then missed() end
    local move, side, most = gates:move(1), gates:side(1), gates:points(1)
    local full, none = FULL, NONE
    if move == "backward" then full, none = FULL_BACKWARD, NONE_BACKWARD end
    local got = points_for(most, off, full, none)
    score += got
    could += most
    done += 1
    through += 1
    best.submit(score, level.name)
    if t0 < 0 then t0 = at end
    t1 = at
    local said
    if got == most then
        said = "FULL POINTS"
    elseif side ~= 0 and held and held * side < -full then
        said = "WRONG SIDE"
    else
        local how = if move == "level" then "OFF LEVEL" elseif side == 0 then "OFF" elseif off > 0 then "TOO FAR" else "SHORT"
        said = string.format("%d° %s", math.round(math.abs(off)), how)
    end
    gates:score(got, said)
    sound.play(if got == most then "bonus" elseif got > 0 then "pass" else "miss")   -- (through it, for nothing)
    columns:add(got, most)
    carry_on()
end

-- Flown by the side of the first gate.
function mode.miss(thing)
    missed()
    hud.flash("MISSED", "bad")
    carry_on()
end

-- The first gate was not flown to in time: it is missed, and the others come down for new ones.
function mode.expire(thing)
    missed()
    hud.flash("TOO LATE", "bad")
    gates:take_down()
    carry_on()
end

-- The panel: another level is another race, from the start; the distance is for the gates put up from now on.
function mode.settings_changed()
    spread = math.clamp((settings.race_gap or 100) / 100, 0.5, 2)
    if gates and not gates.gone then gates.spread = spread end
    local now = LEVELS[math.clamp(math.round(settings.race_level or 0), 0, #LEVELS - 1) + 1]
    if now == level then return end
    level = now
    best.show(level.name)
    new_race()
    ready()
    if flying then show() end
end

function mode.show() show() end

function mode.land()
    flying = false
    gates:take_down()
    columns:sum()
    if done > 0 then summary(false) else ready() end
end

best.show(level.name)
ready()

return mode
