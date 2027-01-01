-- Freestyle Playground: stations are up all at once, flown in any order for one score. With the option LEVEL at EASY:
--
--   the dive tower   four rings one over the other, dived through from the top: ten points for
--                    each metre a second down them, all of it down the middle, half at the rings'
--                    edges. It counts once the quad is level again above the floor
--   the trick box    a cube in the air that asks for a move. Any trick turned in it scores its
--                    points, the move asked for twice; then the box asks for another
--   the loop gate    through it, over the top and through it again: 300 points, 40 less for each
--                    second it took and never under 60; all of it through the middle both times,
--                    half at the edge
--
-- MEDIUM has a chimney and a tower crane as well, HARD an unfinished block, half a bridge and a mast of hoops with them, each
-- with lines of its own to fly: structures.luau says which. HARD gives less room past the edges of their openings.
--
-- A station scored within 12 seconds of another one counts double, and the next three times; five times at HARD.
--
-- The option HEIGHT is how high the tower's top ring is; the box, the gate and the tower's floor go up with it. The
-- pilot's button held for a second takes the next height, and pressed briefly puts the stations up somewhere else.
--
-- What is where: tower.luau, box.luau and gate.luau are the stations' rules, spots.luau finds room for them, look.luau
-- draws them, and moves.luau has the moves the box asks for. lines.luau is a structure and its lines, and sights.luau draws
-- it. Here is the score, and what the pilot reads.
local new_tower = require("tower").new
local new_box = require("box").new
local new_gate = require("gate").new
local spots = require("spots")
local look = require("look")
local height = require("height")
local lines = require("lines")
local sights = require("sights")
local structures = require("structures")

local mode = {}

local CHAIN = 12        -- seconds: another station within this is multiplied,

-- By this at the most; the hardest moves the box may ask for (0 to 2); so far past an opening's edge still counts, metres;
-- and which structures there are.
local LEVELS = {
    { most = 3, moves = 0, margin = 1.5, has = {} },
    { most = 3, moves = 1, margin = 1.5, has = { "chimney", "crane" } },
    { most = 5, moves = 2, margin = 0.8, has = { "bridge", "crane", "block", "mast", "chimney" } },      -- (the widest first: it is the hardest to find room for)
}
local level = LEVELS[1]

local tower, box, gate = nil, nil, nil
local built = {}        -- the structures of this level, by name
local flown = 0         -- lines flown at them
local score, dives, tricks, loops = 0, 0, 0, 0
local last_dive = 0     -- the last dive's points; 0: none, or it ended under the floor
local best_dive = 0     -- of every flight
local asked = 0         -- moves the box asked for that were flown
local chain, chain_at, chain_from = 0, -math.huge, nil
local down = false      -- landed, and not up again
local before = 0        -- the best score before this flight; 0: none, or beaten already
local far = false       -- too far out, as of the last picture
local was_at = nil      -- where the quad was in the last picture

-- A station's points, times what the chain is at. That figure: 1 and up. more: heard as more than
-- its points, as a chain is.
local function add(station, points, more)
    if time.now - chain_at > CHAIN then
        chain = 0
    elseif station ~= chain_from then
        chain = math.min(chain + 1, level.most - 1)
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
        local line = string.format("FROM OVER %.0f M, DOWN THROUGH ALL %d", tower.top, tower.rings)
        if best_dive > 0 then line ..= "   BEST " .. best_dive end
        hud.sub(line, "important")
    end
end

-- The structure a line is flown at, or else the one the quad has just come to: what there is to fly there.
local function at_hand()
    local near = nil
    for _, id in level.has do
        local s = built[id]
        if s and s.placed then
            if s.line then return s end
            if s.near and time.now - s.near_at < 6 and (not near or s.away < near.away) then near = s end
        end
    end
    return near
end

-- What there was no room for, said in the first moments.
local function left_out()
    local names = {}
    for _, id in level.has do if not built[id].placed and built[id].tries > 2 then table.insert(names, built[id].name) end end
    return if #names > 0 and time.run < 20 then table.concat(names, ", ") else nil
end

local function say()
    hud.bar(nil)
    local s = at_hand()
    if tower.through > 0 or tower.pulling or tower.pull_out or far or not (tower.placed or box.placed or gate.placed) then
        say_dive()
    elseif gate.looping then
        hud.title(if gate.over then "BACK THROUGH IT" else "OVER THE TOP")
        hud.sub("LOOP THE GATE: THE QUICKER, THE MORE", "important")
        hud.bar(1 - gate.since / gate.within)
    elseif s and s.line then
        hud.title(string.format("%s  %d OF %d", s.line.name, s.step + 1, #s.line.steps))
        hud.sub(s.line.steps[s.step + 1].says or s.line.hint or "THROUGH THE NEXT ONE", "important")
    elseif box.inside and box.asked then
        hud.title(box.asked)
        hud.sub("IN THE BOX: TWICE THE POINTS FOR IT, ANY TRICK SCORES", "important")
    elseif s and time.now - chain_at > 3 then
        hud.title(s.name)
        hud.sub(string.format("%s: %d", s.def.lines[1].hint, s.def.lines[1].points), "important")
    elseif left_out() then
        hud.title("PLAYGROUND " .. score)
        hud.sub("NO ROOM HERE FOR: " .. left_out(), "important")
    else
        hud.title("PLAYGROUND " .. score)
        local line = ""
        if time.now - chain_at < CHAIN then
            line = if chain + 1 < level.most then string.format("ANOTHER STATION NOW: x%d   ", chain + 2) else string.format("x%d   ", level.most)
        end
        if tower.raised and tower.placed and drone.height < tower.floor then      -- (all of it may be over the picture)
            line ..= string.format("CLIMB TO %.0f M   ", tower.top)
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
    local more = if #level.has > 0 then string.format("  %d %s", flown, if flown == 1 then "LINE" else "LINES") else ""
    hud.sub(string.format("%d %s  %d %s  %d %s%s   BEST %d", dives, if dives == 1 then "DIVE" else "DIVES", tricks, if tricks == 1 then "TRICK" else "TRICKS",
        loops, if loops == 1 then "LOOP" else "LOOPS", more, math.max(best.value or 0, score)))
end

local function words()
    if down then summary() else say() end
end

-- ---- what the stations say happened

-- Through all the rings and level again above the floor: so fast down them, so far off their middles (0 to 1).
local function dived(speed, off)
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
local function too_low()
    last_dive = 0
    hud.flash("BELOW THE FLOOR: NO POINTS", "bad")
    sound.play("miss")
end

-- Down past a ring and not through it: the dive is from the top again.
local function missed_ring()
    hud.flash("MISSED THE RING", "bad")
    sound.play("miss")
end

-- The goggles read a trick: its name and the Trick Score's points for it. Only one turned in the box is ours.
function mode.trick(t)
    if down or not box then return end
    local right = box.trick(t)
    if right == nil then return end
    hud.streaks(1)
    local name, points = t.name, t.points
    if right then points *= 2 end
    local m = add(box, points, right)
    tricks += 1
    if m > 1 then
        hud.flash(string.format("%s +%d  x%d", name, points, m), if right then "good" else "bad")
    else
        hud.flash(string.format("%s +%d", name, points), if right then "good" else "bad")
    end
    if right then   -- another move: the first two easy ones, the next three harder, then any, if the level has those
        asked += 1
        box.level = math.min(level.moves, if asked < 2 then 0 elseif asked < 5 then 1 else 2)
        box.ask()
    end
    say()   -- (a trick is read between two pictures: the words are of now)
end

-- Through the gate, over the top and through again: in so many seconds, so far off its middle (0 to 1).
local function looped(secs, off)
    hud.streaks(1)
    local points = math.round(math.max(60, 300 - 40 * secs) * (1 - 0.5 * off))
    local m = add(gate, points)
    loops += 1
    if m > 1 then
        hud.flash(string.format("LOOP +%d  x%d", points, m), "good")
    else
        hud.flash(string.format("LOOP +%d", points), "good")
    end
end

-- A line at a structure: so far off the middles of its openings (0 to 1).
local function lined(s, l, off)
    hud.streaks(1)
    local points = math.round(l.points * (1 - 0.5 * off))
    local m = add(s, points, true)
    flown += 1
    hud.flash(if m > 1 then string.format("%s +%d  x%d", l.name, points, m) else string.format("%s +%d", l.name, points), "good")
end

-- Begun, and not flown to its end in time.
local function lost(l)
    hud.flash(l.name .. ": TOO LATE", "bad")
    sound.play("miss")
end

-- ---- the flight

-- All of it anew, and the score from nothing. The pilot is led to the tower only while it is dived.
function mode.start()
    button.claim(true)
    level = LEVELS[(settings.level or 0) + 1]
    tower = new_tower({ ring = function() hud.streaks(1) end, dive = dived, low = too_low, missed = missed_ring })
    box = new_box()
    gate = new_gate({ loop = looped })
    built = {}
    for _, id in level.has do built[id] = lines.new(structures[id], level.margin, { line = lined, step = function() hud.streaks(1) end, lost = lost }) end
    flown = 0
    look.clear()
    sights.clear()
    was_at = drone.pos
    score, dives, tricks, loops = 0, 0, 0, 0
    last_dive, asked = 0, 0
    before = best.value or 0
    chain, chain_at, chain_from = 0, -math.huge, nil
    far = false   -- (not known again before the next picture)
    words()
end

-- Where the stations that are up stand, but for this one.
local function others(than)
    local all = {}
    for _, s in { tower, box, gate } do
        if s ~= than and s.placed then table.insert(all, { at = s.where(), wide = s.wide }) end
    end
    for _, s in built do
        if s ~= than and s.placed then table.insert(all, { at = s.where(), wide = s.wide }) end
    end
    return all
end

-- The next height, in flight: every station stays where it is and stands higher or lower. The score goes on.
local function other_height()
    if not height.next() then
        hud.flash("NO OTHER HEIGHT UNDER THIS CEILING", "bad")
        return
    end
    for _, s in { tower, box, gate } do s.raise() end
    for _, s in built do s.raise() end
    scene.clear()                              -- (all of it is drawn anew, up there)
    look.clear()
    sights.clear()
    last_dive = 0
    hud.flash(if tower.placed then string.format("HEIGHT %.0f M", tower.top) else "ANOTHER HEIGHT", "good")
end

-- The pilot's button. It is ours to read (button.claim): held for HOLD seconds it is the next height, let go sooner it is
-- all of it somewhere else, from the start, as in every game. (Held for 5 s, the goggles hide the mod's things.)
local HOLD = 1
local pressed_at, was_down = nil, true         -- (one that was held before the flight is none)
local function press()
    local is_down = button.down
    if is_down and not was_down then
        pressed_at = time.now
    elseif is_down and pressed_at and time.now - pressed_at >= HOLD then
        pressed_at = nil
        other_height()
    elseif not is_down and pressed_at then
        pressed_at = nil
        scene.clear()
        mode.start()
    end
    was_down = is_down
end

function mode.update(dt)
    press()
    local at = drone.pos
    spots.fly(at)
    tower.fly(was_at, at, dt)
    for _, id in level.has do built[id].fly(was_at, at, dt, others(built[id])) end      -- (before the box and the gate, which find room anywhere)
    box.fly(at, others(box))
    gate.fly(was_at, at, dt, others(gate))
    was_at = at
    look.draw(tower, box, gate)
    sights.draw(built)
end

-- Another height or level, chosen on the ground: the next take-off puts them up there. What still stands from the last flight,
-- at the height before, comes down.
function mode.settings_changed()
    height.menu()
    if not down then return end
    tower, box, gate, built = nil, nil, nil, {}
    scene.clear()
    look.clear()
    sights.clear()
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
    box.inside = false   -- (the flight is over: not in the box any more, and a loop begun is not closed)
    gate.looping, gate.over, gate.dir = false, false, 0
    best.submit(score)
    summary()
end

-- On the ground: what was up stays in the picture until the next take-off.
function mode.ground()
    if not tower or not down then return end
    if scene.count() == 0 then
        look.clear()
        sights.clear()
    end
    look.draw(tower, box, gate)
    sights.draw(built)
end

return mode
