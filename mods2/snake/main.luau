-- Snake: pellets hang in the air to be taken, and the way you flew stays behind you as a tail,
-- longer with each pellet. Fly into it and the run is over; over or under it is fair. The next
-- pellet taken starts another run.
local tail = require("tail")
local pellets = require("pellets")
local mode = {}

local START = 30        -- the tail at first, metres
local GROW = 15         -- longer by this with each pellet
local MOST = 600        -- and never longer
local AGAIN = 8         -- seconds after a hit: the next run starts by itself

local state = "run"     -- "run", or "over": the tail was hit
local score, last, before = 0, 0, 0
local over_at = 0
local was               -- where the quad was in the picture before

local function new_run()
    state, score = "run", 0
    before = best.value or 0
    tail.reset()
end

function mode.start()
    scene.clear()
    tail.start(START)
    pellets.start()
    new_run()
    last, was = 0, nil
end

local function tail_hit()
    state = "over"
    over_at = time.now
    last = score
    hud.flash("TAIL HIT", "bad")
    sound.play("over")
end

local function taken()
    if state == "over" then new_run() end   -- the next run starts with it
    score += 1
    tail.grow(math.min(MOST, START + GROW * score))
    best.submit(score)
    if before > 0 and score == before + 1 then
        hud.flash("BEST " .. score, "good")
        sound.play("best")
    else
        sound.play("point", { pitch = -math.min(5, score // 4) })   -- (the longer the snake, the deeper)
    end
    hud.streaks(1.5)
end

function mode.update(dt)
    if state == "over" and time.now - over_at > AGAIN then new_run() end
    -- One way flown from the picture before to this one, or the place was lost in between.
    local pos = drone.pos
    local joined = was ~= nil and dt > 0 and dt <= 0.3 and vector.magnitude(pos - was) <= 60 * dt + 3
    if tail.fly(joined) then tail_hit() end
    for _ = 1, pellets.fly(if joined then was else pos) do taken() end
    pellets.put_up(tail)
    pellets.draw()
    was = pos
end

local function title()
    local n = if state == "run" then score else last
    hud.title(n .. (if n == 1 then " PELLET" else " PELLETS"))
end

function mode.show()
    title()
    local top = best.value or 0
    if state == "over" then
        hud.sub(string.format("RUN OVER   BEST %d   THE NEXT PELLET STARTS ANOTHER", top), "important")
    elseif tail.in_the_way() then
        hud.sub("YOUR TAIL IS AHEAD", "warn")
    else
        -- (with no pellet up, the goggles' own line has the place: too far out, or no room)
        hud.sub(string.format("TAIL %.0f M   BEST %d", tail.length(), top), if pellets.count() > 0 then "important" else nil)
    end
end

function mode.land()
    if state == "run" then last = score end
    state = "over"
    title()
    hud.sub("BEST " .. (best.value or 0))
end

return mode
