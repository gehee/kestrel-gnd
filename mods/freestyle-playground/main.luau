-- Freestyle Playground: three stations are up at once, flown in any order for one score.
--
--   the dive tower   three rings one over the other, dived through from the top: ten points for
--                    each metre a second down them, all of it down the middle, half at the rings'
--                    edges. It counts once the quad is level again above the floor
--   the trick box    a cube in the air that asks for a move. Any trick turned in it scores its
--                    points, the move asked for twice; then the box asks for another
--   the loop gate    through it, over the top and through it again: 300 points, 40 less for each
--                    second it took and never under 60; all of it through the middle both times,
--                    half at the edge
--
-- A station scored within 12 seconds of another one counts double, and the next three times.
local mode = {}

local CHAIN = 12        -- seconds: another station within this is multiplied,
local MOST = 3          -- by this at the most

local tower, box, gate = nil, nil, nil
local score, dives, tricks, loops = 0, 0, 0, 0
local last_dive = 0     -- the last dive's points; 0: none, or it ended under the floor
local best_dive = 0     -- of every flight
local asked = 0         -- moves the box asked for that were flown
local chain, chain_at, chain_from = 0, -math.huge, nil
local down = false      -- landed, and not up again
local before = 0        -- the best score before this flight; 0: none, or beaten already
local far = false       -- too far out, as of the last picture

-- A station's points, times what the chain is at. That figure: 1, 2 or 3. more: heard as more than
-- its points, as a chain is.
local function add(station, points, more)
    if time.now - chain_at > CHAIN then
        chain = 0
    elseif station ~= chain_from then
        chain = math.min(chain + 1, MOST - 1)
    end
    chain_at, chain_from = time.now, station
    score += points * (1 + chain)
    if before > 0 and score > before then
        sound.play("best")
        before = 0
    else
        sound.play(if more or chain > 0 then "bonus" else "point")
    end
    return 1 + chain
end

-- ---- what the pilot reads

-- The dive has the most to say, and to warn of; and with nothing up, why.
local function say_dive()
    if tower.low_ceiling then
        hud.title("FREESTYLE PLAYGROUND")
        hud.sub("NO ROOM UNDER THE CEILING SET", "warn")
        return
    end
    local diving = tower.through > 0 or tower.pulling
    if tower.pull_out then
        hud.title("PULL OUT")
    elseif tower.pulling then
        hud.title("LEVEL OUT")
    elseif diving then
        hud.title(string.format("RING %d OF %d", tower.through + 1, tower.rings))
    elseif last_dive > 0 then
        hud.title("DIVE " .. last_dive)
    else
        hud.title("FREESTYLE PLAYGROUND")
    end
    if far then
        hud.sub("")   -- (the goggles' own line: fly back)
    elseif not tower.placed and tower.no_room then
        if tower.narrow then
            hud.sub(string.format("THE PLAY AREA IS TOO NARROW: %.0f M NEEDED", tower.width), "warn")
        else
            hud.sub(string.format("NO ROOM IN THE PLAY AREA %.0f M FROM THE TAKE-OFF", tower.clear_of_home), "warn")
        end
    elseif not tower.placed then
        hud.sub("LOOKING FOR ROOM", "important")
    elseif diving or tower.pull_out then
        hud.sub(string.format("FLOOR %.0f M", tower.floor), if tower.pull_out then "warn" else "important")
    else
        local line = string.format("FROM OVER %.0f M, DOWN THROUGH ALL THREE", tower.top)
        if best_dive > 0 then line ..= "   BEST " .. best_dive end
        hud.sub(line, "important")
    end
end

local function say()
    hud.bar(nil)
    if tower.through > 0 or tower.pulling or tower.pull_out or far or not (tower.placed or box.placed or gate.placed) then
        say_dive()
    elseif gate.looping then
        hud.title(if gate.over then "BACK THROUGH IT" else "OVER THE TOP")
        hud.sub("LOOP THE GATE: THE QUICKER, THE MORE", "important")
        hud.bar(1 - gate.since / gate.within)
    elseif box.inside and box.asked then
        hud.title(box.asked)
        hud.sub("IN THE BOX: TWICE THE POINTS FOR IT, ANY TRICK SCORES", "important")
    else
        hud.title("PLAYGROUND " .. score)
        local line = ""
        if time.now - chain_at < CHAIN then
            line = if chain + 1 < MOST then string.format("ANOTHER STATION NOW: x%d   ", chain + 2) else string.format("x%d   ", MOST)
        end
        line ..= if box.asked then "BOX: " .. box.asked else "ANY ORDER"
        local top = best.value or 0
        if top > 0 then line ..= "   BEST " .. top end
        hud.sub(line, "important")
    end
end

-- How it went: read for a while after landing.
local function summary()
    hud.title("PLAYGROUND " .. score)
    hud.sub(string.format("%d %s  %d %s  %d %s   BEST %d", dives, if dives == 1 then "DIVE" else "DIVES", tricks, if tricks == 1 then "TRICK" else "TRICKS",
        loops, if loops == 1 then "LOOP" else "LOOPS", math.max(best.value or 0, score)))
end

local function words()
    if down then summary() else say() end
end

-- ---- what the stations say happened

-- Through all three rings and level again above the floor: so fast down them, so far off their middles (0 to 1).
function mode.dive(thing, speed, off)
    last_dive = math.round(10 * speed * (1 - 0.5 * off))
    dives += 1
    local top = last_dive > best_dive
    best_dive = math.max(best_dive, last_dive)
    local m = add(tower, last_dive)
    if m > 1 then
        hud.flash(string.format("DIVE %d  x%d", last_dive, m), "good")
    elseif top then
        hud.flash(string.format("BEST DIVE %d", last_dive), "good")
    else
        hud.flash(string.format("DIVE %d", last_dive), "bad")
    end
end

-- Under the floor before it was level.
function mode.dive_low(thing)
    last_dive = 0
    hud.flash("BELOW THE FLOOR: NO POINTS", "bad")
    sound.play("miss")
end

-- Down past a ring and not through it: the dive is from the top again.
function mode.dive_missed(thing)
    hud.flash("MISSED THE RING", "bad")
    sound.play("miss")
end

-- A trick was turned in the box: its name, the Trick Score's points for it, and whether it is the move asked for.
function mode.box_trick(thing, name, points, right)
    if right then points *= 2 end
    local m = add(box, points, right)
    tricks += 1
    if m > 1 then
        hud.flash(string.format("%s +%d  x%d", name, points, m), if right then "good" else "bad")
    else
        hud.flash(string.format("%s +%d", name, points), if right then "good" else "bad")
    end
    if right then   -- another move: the first two easy ones, the next three harder, then any
        asked += 1
        box.level = if asked < 2 then 0 elseif asked < 5 then 1 else 2
        box:ask()
    end
    say()   -- (a trick is read between two pictures: the words are of now)
end

-- Through the gate, over the top and through again: in so many seconds, so far off its middle (0 to 1).
function mode.loop(thing, secs, off)
    local points = math.round(math.max(60, 300 - 40 * secs) * (1 - 0.5 * off))
    local m = add(gate, points)
    loops += 1
    if m > 1 then
        hud.flash(string.format("LOOP +%d  x%d", points, m), "good")
    else
        hud.flash(string.format("LOOP +%d", points), "good")
    end
end

-- ---- the flight

-- All three anew, and the score from nothing. The tower is led to only while it is dived.
function mode.start()
    tower = world.add("dive_tower", { lead = false, label = "DIVE" })
    box = world.add("trick_box", { apart = 28 })
    gate = world.add("loop_gate", { apart = 28, label = "LOOP" })
    score, dives, tricks, loops = 0, 0, 0, 0
    last_dive, asked = 0, 0
    before = best.value or 0
    chain, chain_at, chain_from = 0, -math.huge, nil
    far = false   -- (not known again before the next picture)
    words()
end

-- (placed again: what there was no room for is looked for at once)
function mode.again()
    words()
end

function mode.show()
    down = false
    far = field.far
    say()
end

function mode.land()
    down = true
    best.submit(score)
    summary()
end

return mode
