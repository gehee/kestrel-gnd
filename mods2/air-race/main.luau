-- Air Race: twelve gates in the air, each to be flown through as the drawing in it shows - level,
-- banked 45 or 90 degrees, upside down or backward. A gate gives the points that stand over it,
-- fewer the farther off the quad was held as it went through. One flown by, or not flown to in
-- time, is missed. After the twelfth the race is summed up, and the next starts by itself.
--
-- Three levels (the panel's Race Level), a best for each: EASY has level gates and 45 degrees,
-- MEDIUM 90 degrees too, HARD upside down and backward as well.
--
-- course.luau lays the gates and reads how the quad went through; hoops.luau, line.luau, signs.luau and columns.luau
-- draw them; area.luau knows the play area; look.luau has the sums of drawing.
local course = require("course")
local look = require("look")
local hoops = require("hoops")
local line = require("line")
local signs = require("signs")
local columns = require("columns")
local mode = {}

local GATES = 12        -- in a race
local AHEAD = 3         -- up at a time, 3 at the most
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
local state = "ready"       -- "ready": no gates up yet; "run"; "over": all twelve done with
local flying = false
local up = course.up         -- the gates in the air, the next one first
local through_one = false   -- a gate was flown through in this picture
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

-- What a gate gives, what it is called, and how near to what it asks is all of its points.
local function points(g) return POINTS[g.move] end
local function words(g)
    if g.side == 0 then return WORDS[g.move] end
    return string.format("%s %d°", if g.side < 0 then WORDS.left else WORDS.right, if g.move == "bank45" then 45 else 90)
end
local function full(g) return if g.move == "backward" then FULL_BACKWARD else FULL end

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
    if up[1] then
        hud.sub(string.format("%s   GATE %d OF %d   %s   %d POINTS", level.name, done + 1, GATES, words(up[1]), points(up[1])), "important")
    elseif course.no_room and not field.far then
        hud.sub("THE PLAY AREA IS TOO SMALL FOR THIS", "warn")
    else
        -- (too far out: the goggles' own line has that)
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
    course.gap, course.gap_more = level.gap, level.gap_more
    course.begin(plan)
    signs.clear()
    columns.clear()
end

-- The goggles have taken everything away: it is put up again as it is needed.
local function lost()
    for _, part in { hoops, line, signs, columns } do part.lost() end
end

function mode.start()
    course.ahead, course.late = AHEAD, LATE
    lost()
    new_race()
    if flying then show() else ready() end
end

function mode.update(dt)
    flying = true
    through_one = false
    course.look(dt)
    course.lift()
    if state == "over" then
        local left = math.ceil(over_at + AGAIN - time.now)
        if left >= 1 and left <= 3 and left ~= counted then
            counted = left
            sound.play("count")
        end
        if time.now - over_at > AGAIN then new_race() end
    end
    if state == "ready" and not field.far and time.now >= look_at then
        if course.lay() then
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
    local most = points(up[1])
    could += most
    done += 1
    if t0 < 0 then t0 = time.now end
    t1 = time.now
    course.drop()
    signs.missed()
    sound.play("miss")
    columns.add(0, most)
end

-- A gate is done with: the next ones, or that was the race.
local function carry_on()
    course.due(LATE)
    if done >= GATES then
        state = "over"
        over_at = time.now
        sound.play(if before > 0 and score > before then "best" else "done")
        course.take_down()
        columns.after(1)
    else
        course.grow()
        if not up[1] then                  -- no room for another from here: laid anew, from where the quad is
            state = "ready"
            look_at = time.now
        end
    end
end

-- Through a gate: the first, or the one after it - then the first was missed.
function mode.pass(thing, how)
    local g = thing.data.gate
    local i, off, held, at = course.flown(g, how)
    if not i or through_one then return end
    through_one = true
    -- off: how many degrees from what the gate asks, less than 0 short of it; held: the angle itself, right side down
    -- or the nose to the right more than 0 (nil: it was not held in any such way, flying backwards through a bank)
    if i > 1 then missed() end
    local move, side, most = g.move, g.side, points(g)
    local full, none = full(g), if move == "backward" then NONE_BACKWARD else NONE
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
    course.drop()
    signs.flown(g, at, held or course.ask(g) + 180, off, got, most, said)
    if got > 0 then hud.streaks(1) end      -- (only for one that gave something)
    sound.play(if got == most then "bonus" elseif got > 0 then "pass" else "miss")   -- (through it, for nothing)
    columns.add(got, most)
    carry_on()
end

-- Flown by the side of the first gate.
local function miss()
    missed()
    hud.flash("MISSED", "bad")
    carry_on()
end

-- The first gate was not flown to in time: it is missed, and the others come down for new ones.
local function expire()
    missed()
    hud.flash("TOO LATE", "bad")
    course.take_down()
    carry_on()
end

-- The panel: another level is another race, from the start; the distance is for the gates put up from now on.
function mode.settings_changed()
    course.spread = math.clamp((settings.race_gap or 100) / 100, 0.5, 2)
    local now = LEVELS[math.clamp(math.round(settings.race_level or 0), 0, #LEVELS - 1) + 1]
    if now == level then return end
    level = now
    best.show(level.name)
    new_race()
    ready()
    if flying then show() end
end

local function draw()
    look.frame()
    hoops.show(up, hud.colors, course.margin)
    line.show(up, hud.colors)
    signs.show(up, hud.colors, points, words, full)
    signs.readout(up, hud.colors, full)
    columns.show(hud.colors)
end

-- In every picture, after a gate that was flown through was told of.
function mode.show()
    if not through_one then
        local what = course.left()
        if what == "miss" then miss() elseif what == "expire" then expire() end
    end
    course.watch()
    draw()
    show()
end

-- On the ground: how the race went is still read there.
function mode.ground(dt)
    if drone.flying then return end
    look.frame()
    signs.readout(up, hud.colors, full)
    columns.show(hud.colors)
end

function mode.land()
    flying = false
    course.take_down()
    lost()
    columns.sum()
    if done > 0 then summary(false) else ready() end
end

best.show(level.name)
ready()

return mode
