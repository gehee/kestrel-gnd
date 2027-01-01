-- Snake: pellets hang in the air to be taken, and the way you flew stays behind you as a tail,
-- longer with each pellet. Fly into it and the run is over; over or under it is fair. The next
-- pellet taken starts another run.
local mode = {}

local START = 30        -- the tail at first, metres
local GROW = 15         -- longer by this with each pellet
local MOST = 600        -- and never longer
local AGAIN = 8         -- seconds after a hit: the next run starts by itself

local state = "run"     -- "run", or "over": the tail was hit
local tail, pellets = nil, nil
local score, last, before = 0, 0, 0
local over_at = 0

local function new_run()
    state, score = "run", 0
    before = best.value or 0
    tail:reset()
end

function mode.start()
    world.streaks(1.5)
    tail = world.add("trail", { length = START })
    pellets = world.add("pellets", { count = 3, take = 3, near = 30, far = 70, apart = 15, clear_of = tail, clear_by = 8 })
    new_run()
    last = 0
end

function mode.update(dt)
    if state == "over" and time.now - over_at > AGAIN then new_run() end
end

-- Flown into the tail.
function mode.hit(thing)
    state = "over"
    over_at = time.now
    last = score
    hud.flash("TAIL HIT", "bad")
    sound.play("over")
end

function mode.take(thing)
    if state == "over" then new_run() end   -- the next run starts with it
    score += 1
    tail.length = math.min(MOST, START + GROW * score)
    best.submit(score)
    if before > 0 and score == before + 1 then
        hud.flash("BEST " .. score, "good")
        sound.play("best")
    else
        sound.play("point", { pitch = -math.min(5, score // 4) })   -- (the longer the snake, the deeper)
    end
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
    elseif tail.ahead then
        hud.sub("YOUR TAIL IS AHEAD", "warn")
    else
        -- (with no pellet up, the goggles' own line has the place: too far out, or no room)
        hud.sub(string.format("TAIL %.0f M   BEST %d", tail.length, top), if pellets.count > 0 then "important" else nil)
    end
end

function mode.land()
    if state == "run" then last = score end
    state = "over"
    title()
    hud.sub("BEST " .. (best.value or 0))
end

return mode
