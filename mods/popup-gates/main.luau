-- Pop-up Gates: one gate at a time, somewhere ahead, for a few seconds. Through it, the next.
-- Gates in a row score more: as many points as there are in a row, 5 at most.
local mode = {}

local ROW = { 0, 2, 4, 7 }   -- a gate more in a row sounds higher: semitones, for its points

local score, passed, streak, best_streak, best_score = 0, 0, 0, 0, 0
local gate = nil
local spots = nil       -- the pilot's own map: its gates; nil: they come up ahead
local at = 0            -- which of them is up
local asked = 0         -- and since when
local before = 0        -- the best before this flight; 0: none, or beaten already

-- One of the map's: another than the last, and not right here.
local function another()
    local far = {}
    for i, spot in spots do
        if i ~= at and (not drone.pos or vector.magnitude(spot.pos - drone.pos) > 12) then table.insert(far, i) end
    end
    return if #far > 0 then far[rng.int(1, #far)] else at % #spots + 1
end

-- The next gate, after so many seconds: 40 to 80 m ahead, or one of the map's.
local function next_gate(after)
    if spots then
        at, asked = another(), time.now + after
        local spot = spots[at]
        gate = world.add("ring", {
            place = { at = spot.pos, facing = spot.facing },
            radius = spot.size / 2,
            color = "next",
            after = after,
        })
        hud.bar(gate)
        return
    end
    gate = world.add("ring", {
        place = { ahead = { 40, 80 }, spread = 70, clear_of_home = 15 },
        radius = 3,
        color = "next",
        after = after,
    })
    hud.bar(gate)
end

function mode.start()
    spots = if content.fields and #content.fields.gate > 1 then content.fields.gate else nil
    at = 0
    score, passed, streak, best_streak = 0, 0, 0, 0
    before = best.value or 0
    next_gate(0)
end

-- One of the map's that cannot come up here (it is out of the play area): the next.
function mode.update(dt)
    if spots and not gate.up and time.now - asked > 1 then
        world.remove(gate)
        next_gate(0)
    end
end

-- It is up: time to turn and fly there at 7 m/s (1 in a room), shorter as the row grows.
function mode.placed(thing)
    local pace = field.indoor and 1 or 7
    thing.life = math.min(if spots then 40 else 16, math.max(8, thing.dist / pace + 4)) * math.max(0.6, 1 - 0.04 * streak)
end

function mode.pass(thing)
    passed += 1
    streak += 1
    best_streak = math.max(best_streak, streak)
    local points = math.min(streak, 5)
    score += points
    best_score = math.max(best_score, score)
    best.submit(score)
    hud.flash("+" .. points, "good")
    if before > 0 and score > before then
        sound.play("best")
        before = 0
    else
        if points == 5 then sound.play("bonus") else sound.play("pass", { pitch = ROW[points] }) end
    end
    next_gate(0)
end

function mode.expire(thing)
    streak = 0
    hud.flash("TOO LATE", "bad")
    sound.play("miss")
    next_gate(1)
end

-- What the pilot reads, each picture.
function mode.show()
    hud.title("SCORE " .. score)
    hud.sub(string.format("%d IN A ROW   GATE %.0f M", streak, gate.dist))
end

function mode.land()
    hud.title("SCORE " .. score)
    hud.sub(string.format("%d GATES   %d IN A ROW   BEST %d", passed, best_streak, best_score))
end

return mode
