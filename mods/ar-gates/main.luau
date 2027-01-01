-- AR Gates: the pilot's own course, raced against the clock. The goggles record it, keep it, put
-- its gates up, time the laps and show them ("uses": ["courses"]); what is heard and made much of
-- at a gate and at the end of a lap is said here, and who flies along.
local mode = {}

local RABBIT = { 0, 1, 2, 3, 5, 10 }    -- percent faster, for each choice of PACE RABBIT
local LINES = { 0, 1, 3 }               -- flights, for each of GHOST LINES
local SAID = 3                          -- seconds a lap's time is shown

local function mates()
    course.ghost(settings.ghost)
    course.rabbit(RABBIT[settings.rabbit + 1])
    course.lines(LINES[settings.lines + 1])
end
mates()
mode.settings_changed = mates

local function clock(s)
    local m = s // 60
    return m > 0 and string.format("%d:%05.2f", m, s - m * 60) or string.format("%.2f", s)
end

function mode.gate(n) sound.play("pass") end

-- Through gate 1, and no lap before it: the first of these.
function mode.lap_start(first)
    if first then sound.play("go") end
end

function mode.lap(lap)
    -- (the first lap there ever was is the best too, and not to be made much of)
    sound.play(lap.best and lap.before and "best" or "lap")
    hud.flash((lap.best and "BEST LAP " or "LAP ") .. clock(lap.time), lap.best and "good" or "bad", SAID)
end

return mode
