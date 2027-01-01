-- AR Gates: a course of gates, raced against the clock. It is the pilot's own, which the goggles record, keep, time
-- and write ("uses": ["courses"]), or one that is made here, EASY to HARD (levels.luau). Its gates, the line through them and who flies along are put up here, from the
-- models in assets/; and what is heard and made much of at a gate and at the end of a lap is said here.
local gates = require("gates")
local line = require("line")
local mates = require("mates")
local lines = require("lines")
local levels = require("levels")

local RABBIT = { 0, 1, 2, 3, 5, 10 }                       -- percent faster, for each choice of PACE RABBIT
local LINES = { 0, 1, 3 }                                  -- flights, for each of GHOST LINES
local SAID = 3                                             -- seconds a lap's time is shown

local mode = {}

local function clock(s)
    local m = s // 60
    return m > 0 and string.format("%d:%05.2f", m, s - m * 60) or string.format("%.2f", s)
end

local landed = false                                       -- the flight's laps are on the screen, until the next take-off
local made = false                                         -- a course of our own is out, not the pilot's

-- ---- what is told of the race: by the goggles of the pilot's course, by levels.luau of a made one

local told = {}

function told.gate(n)
    sound.play("pass")
    gates.passed(n)
    hud.streaks(1)
end

-- Through gate 1, and no lap before it: the first of these.
function told.lap_start(first)
    if first then sound.play("go") end
    gates.passed(1)
    hud.streaks(1)
    mates.start()
end

function told.lap(lap)
    -- (the first lap there ever was is the best too, and not to be made much of)
    sound.play(lap.best and lap.before and "best" or "lap")
    hud.flash((lap.best and "BEST LAP " or "LAP ") .. clock(lap.time), lap.best and "good" or "bad", SAID)
    mates.lap(lap.time)
end

levels.tell(told)
function mode.gate(n) if not made then told.gate(n) end end
function mode.lap_start(first) if not made then told.lap_start(first) end end
function mode.lap(lap) if not made then told.lap(lap) end end

-- ---- what is in the picture

-- The goggles take everything away before a flight and after it: it is put up again in the next picture.
local function lost()
    for _, part in { gates, line, mates, lines } do part.lost() end
end

function mode.start()
    lost()
    landed = false
    lines.begin()
    levels.start()
end

function mode.land()
    lines.finish()
    mates.keep()
    if made and not levels.no_room then
        landed = true
        local n, all, least = #levels.laps, 0, math.huge
        for _, t in levels.laps do all, least = all + t, math.min(least, t) end
        hud.title(if n > 0 then "BEST LAP " .. clock(least) else levels.name())
        hud.sub(if n == 0 then "NO LAP DONE" else string.format("%s    %d %s    AVERAGE %s    LAST %s", levels.name(), n, if n == 1 then "LAP" else "LAPS", clock(all / n), clock(levels.laps[n])))
    end
    levels.land()
    lost()
end

function mode.field_changed() levels.field() end

-- Another course than in the last picture? (By where its gates stand: two can have one name. Their heights may go
-- with the ground.)
local stood = {}
local function another(places)
    local other = #places ~= #stood
    for i, at in places do
        if other then break end
        local d = at.pos - stood[i]
        other = d.x * d.x + d.y * d.y > 0.25
    end
    stood = {}
    for i, at in places do stood[i] = at.pos end
    return other
end

-- What the pilot reads of a made course; of the pilot's own the goggles have a panel.
local function words(up)
    local name = levels.name()
    local _, time_best = mates.best()
    local best_said = if time_best then clock(time_best) else "--.--"
    best.words(if time_best then best_said .. "  " .. name else "")
    if levels.no_room then
        hud.ready("NO ROOM FOR " .. name, "ANOTHER LEVEL OR A LARGER PLAY AREA")
        hud.title("NO ROOM FOR " .. name)
        hud.sub("ANOTHER LEVEL OR A LARGER PLAY AREA", "warn")
        return
    end
    hud.ready(name, if up then string.format("%d GATES    BEST %s    TAKE OFF AND FLY TO GATE 1", #levels.places, best_said) else "TAKE OFF: ITS GATES COME UP AHEAD")
    if landed then return end
    if not up then
        hud.title(name)
        hud.sub("ITS GATES COME UP IN A MOMENT")
        return
    end
    local title = "GATE 1 TO START"
    if levels.time then
        title = string.format("LAP %d   %s", #levels.laps + 1, clock(levels.time))
        if levels.delta then title ..= string.format("   %+.2f", levels.delta) end
    end
    hud.title(title)
    local what, far = levels.ahead()
    hud.sub(string.format("%s    BEST %s    GATE %d/%d  %.0f M    %s", name, best_said, levels.next, #levels.places, far, what))
end

-- In every picture, in the air and on the ground: a course is there to be looked at before the take-off.
local function picture(dt)
    local colours, eye = hud.colors, drone.pos
    -- (goggles from before this have no course.own, and only the pilot's own courses)
    local ours = settings.course > 0 and not course.recording and course.own ~= nil
    if ours ~= made then
        made, landed = ours, false
        course.own(made)
        gates.clear()
        hud.title("")
        hud.sub("")
    end
    local up = true
    if made then
        local best, best_time = mates.best()
        up = levels.update(best, best_time)
    end
    local race = if made then levels else course
    local places, nextOne = race.places, race.next or 1
    if another(places) then
        gates.other()
        mates.other(places)
    end
    mates.look(race)
    lines.fly()
    lines.show(LINES[settings.lines + 1], colours, eye)
    gates.update(places, nextOne, colours, eye, if made then levels.aim else nil)
    if course.recording or not up then
        line.none()
        mates.none()
    else
        mates.fly(dt)
        if made then line.follow(levels.track, levels.from, levels.back, colours, eye)
        else line.update(places, nextOne, colours, eye) end
        mates.show(settings.ghost, RABBIT[settings.rabbit + 1] / 100, colours, eye)
    end
    if made then words(up) end
end

mode.update = picture
mode.ground = picture

return mode
