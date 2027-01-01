-- POP-UP GATES: one gate at a time comes up somewhere ahead, for a few seconds. Fly through it, and the next comes up.
-- Gates in a row score more: as many points as there are in a row, 5 at most.
--
-- How to read this file: what the gate looks like, where it comes up, what happens to it, what the pilot reads.

-- The model is read here, at the top, while the pilot is still on the ground.
local gate_model = assets.model("assets/gate.glb")          -- white, for a tint; its opening is 6 m across, its glow goes farther

local NOTES = { 0, 2, 4, 7 }       -- the more in a row, the higher the sound: semitones, for 1 to 4 points

local mode = {}

local score, passed, streak, best_streak = 0, 0, 0, 0
local best_score = 0               -- since the goggles were turned on
local to_beat = 0                  -- the best before this flight; 0: none, or beaten already

local gate = nil                   -- the gate that is up, or waits for a place; nil: none
local radius = 3                   -- of its opening, metres
local came_up, life = 0, 0         -- when it came up, and how many seconds it stays
local next_at = 0                  -- when the next one comes up, while there is none

local spots = nil                  -- the gates of the pilot's own map; nil: gates come up ahead
local spot = 0                     -- which of them is up


---- What it looks like

local fading = nil                 -- the gate that was just flown through
local passed_at = 0

-- The model's size for an opening of this radius: all of it, with its glow, is a little wider.
local function size_for(r)
    return 2 * r * gate_model.width / 6
end

-- It grows into place in a quarter of a second, and is in the colour of a warning for its last three.
local function draw_gate()
    local age = time.now - came_up
    gate.size = size_for(radius) * math.clamp(age / 0.25, 0.05, 1)
    gate.tint = if life - age < 3 then hud.colors.warn else hud.colors.next
end

-- A pass: the gate is no longer the one to fly through and fades, and light rushes past the pilot.
local function show_pass()
    if fading then fading:remove() end
    fading, gate = gate, nil
    passed_at = time.now
    fading.target = false
    fading.tint = hud.colors.next
    hud.streaks(1)
end

local function draw_pass()
    if not fading then return end
    local left = 1 - (time.now - passed_at) / 0.6
    if left > 0 then
        fading.alpha = left
    else
        fading:remove()
        fading = nil
    end
end


---- Where it comes up

-- One of the map's gates: another than the last, and not right here.
local function another_spot()
    local far = {}
    for i, s in spots do
        if i ~= spot and vector.magnitude(s.pos - drone.pos) > 12 then table.insert(far, i) end
    end
    return if #far > 0 then far[rng.int(1, #far)] else spot % #spots + 1
end

-- The gate has its place. There is time to turn and fly there at 7 m/s (1 in a room), less of it as the row grows.
local function begin_gate()
    local pace = if field.indoor then 1 else 7
    local longest = if spots then 40 else 16
    came_up = time.now
    life = math.clamp(gate.dist / pace + 4, 8, longest) * math.max(0.6, 1 - 0.04 * streak)
    gate:play("pull", { loop = true })                      -- thin rings run from its rim to its middle
    draw_gate()
end

local function put_up_from_map()
    spot = another_spot()
    local s = spots[spot]
    radius = if field.indoor then 0.5 else s.size / 2
    local pos = field.allowed(s.pos, radius)                -- moved up or down to where a gate may be; nil: out of the field
    if pos then
        gate = scene.add(gate_model, { place = { at = pos, facing = s.facing }, through = radius, target = true })
        begin_gate()
    else
        next_at = time.now + 1                              -- not that one: another in a second
    end
end

local function put_up_ahead()
    radius = if field.indoor then 0.5 else 3
    gate = scene.add(gate_model, {
        place = { ahead = { 40, 80 }, spread = 70, clear_of_home = 15 },
        size = radius * math.sqrt(2),                       -- room is looked for as wide as its opening, without the glow
        through = radius,                                   -- mode.pass is called when it is flown through
        target = true,
    })
    if gate.up then begin_gate() end                        -- if not, mode.placed is called when there is room
end

local function put_up()
    if spots then put_up_from_map() else put_up_ahead() end
end

function mode.placed(thing)
    if thing == gate then begin_gate() end
end


---- What happens to it

function mode.pass(thing)
    if thing ~= gate then return end                        -- the one that fades
    passed += 1
    streak += 1
    best_streak = math.max(best_streak, streak)
    local points = math.min(streak, 5)
    score += points
    best_score = math.max(best_score, score)
    best.submit(score)
    hud.flash("+" .. points, "good")
    if to_beat > 0 and score > to_beat then
        sound.play("best")
        to_beat = 0
    elseif points == 5 then
        sound.play("bonus")
    else
        sound.play("pass", { pitch = NOTES[points] })
    end
    show_pass()
    put_up()
end

local function too_late()
    streak = 0
    hud.flash("TOO LATE", "bad")
    sound.play("miss")
    gate:remove()
    gate = nil
    next_at = time.now + 1
end

function mode.start()                                       -- take-off, or from the start again: the world is empty
    score, passed, streak, best_streak = 0, 0, 0, 0
    to_beat = best.value or 0
    gate, fading = nil, nil
    next_at = time.now
    spots = if content.fields and #content.fields.gate > 1 then content.fields.gate else nil
    spot = 0
end

function mode.update(dt)
    draw_pass()
    if not gate then
        if time.now >= next_at then put_up() end
    elseif gate.up then                                     -- up: it has its place
        draw_gate()
        if time.now - came_up > life then too_late() end
    end
end


---- What the pilot reads

function mode.show()
    local up = gate and gate.up
    hud.title("SCORE " .. score)
    hud.sub(string.format("%d IN A ROW   GATE %.0f M", streak, if up then gate.dist else 0))
    hud.bar(if up then math.clamp(1 - (time.now - came_up) / life, 0, 1) else nil)
end

function mode.land()
    hud.title("SCORE " .. score)
    hud.sub(string.format("%d GATES   %d IN A ROW   BEST %d", passed, best_streak, best_score))
end

return mode
