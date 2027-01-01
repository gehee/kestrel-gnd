-- Ten Rings: ten rings, one after the other, against the clock.
-- The first ring starts the clock and the tenth stops it. A ring left for 20 s moves somewhere else.
--
-- Its three options are in mod.json ("settings"). The goggles draw them on the game's page and keep
-- what the pilot chose; this script only reads them:
--   settings.ring_size   a choice: 0 LARGE, 1 MEDIUM, 2 SMALL
--   settings.distance    a number: 20 to 60, metres
--   settings.moving      a switch: true or false
--
-- Its sounds are its own too: "pass" and "finish" are recipes in sounds.json, "moved" is a file,
-- sounds/moved.wav. A name it has none for is the goggles' own sound of that name ("best").
-- And its ring: assets/ring.glb, made by src/make_ring.py. In it an object named gate_1 is the opening.
local ring_model = assets.model("assets/ring.glb")

local mode = {}

local RINGS = 10
local RADIUS = { 4, 3, 2 }   -- metres, for settings.ring_size 0, 1, 2
local SCALE = { 0, 2, 4, 7, 9, 12, 14, 16, 19 }   -- semitones: each ring sounds higher than the one before
local taken = 0          -- rings flown through in this run
local started = nil      -- time.now at the first ring; nil: the clock is not running
local last = nil         -- the last run's time, seconds
local ring = nil

local function clock(seconds)
    return string.format("%d:%05.2f", seconds // 60, seconds % 60)
end

local WAITS = 20         -- seconds a ring stays, with MOVING RINGS on; it warns in its last 5

local function next_ring()
    if ring then ring:remove() end
    ring = scene.add(ring_model, {
        place = { ahead = { settings.distance, 2 * settings.distance }, spread = 60 },
        size = if field.indoor then 1.2 else RADIUS[settings.ring_size + 1] * ring_model.width,   -- (its opening is 1 m in the file)
        target = true,
    })
end

-- The ring's colour, and whether it has waited too long. thing.data is ours: here, since when it is up.
local function watch_ring()
    if not ring.up then return end
    ring.data.since = ring.data.since or time.now
    local left = if settings.moving then WAITS - (time.now - ring.data.since) else math.huge
    ring.tint = if left < 5 then hud.colors.warn else hud.colors.next
    if left > 0 then return end
    hud.flash("RING MOVED", "bad")           -- another one somewhere else. The clock keeps running
    sound.play("moved")
    next_ring()
end

local function new_run()
    taken, started = 0, nil
    next_ring()
end

function mode.start()
    last, ring = nil, nil                    -- (what was up is gone)
    new_run()
end

function mode.update(dt)
    watch_ring()
end

-- The pilot changed an option (never while armed): the run so far was another game's, so a new one.
-- Ring Size and Ring Distance are marked "difficulty" in mod.json: from now on best.submit and
-- best.value are the best time of the size and the distance chosen.
function mode.settings_changed()
    last = nil
    if ring then new_run() end
end

function mode.pass(thing)
    taken += 1
    if taken == 1 then started = time.now end
    if taken < RINGS then
        hud.flash(taken .. " OF " .. RINGS, "good")
        sound.play("pass", { pitch = SCALE[taken] })
        next_ring()
        return
    end
    -- The tenth: the run's time. best.submit says whether it is a new best.
    last = time.now - started
    if best.submit(last) then
        hud.flash("BEST TIME " .. clock(last), "good")
        sound.play("best")     -- not in sounds.json: the goggles' own
    else
        hud.flash("TIME " .. clock(last), "good")
        sound.play("finish")
    end
    new_run()
end

-- What the pilot reads, each picture.
function mode.show()
    if started then
        hud.title(clock(time.now - started))
        hud.sub(string.format("RING %d OF %d   %.0f M", taken + 1, RINGS, ring.dist))
        hud.bar(taken / RINGS)
    else
        hud.title(if last then "TIME " .. clock(last) else RINGS .. " RINGS")
        hud.sub("THE FIRST RING STARTS THE CLOCK")
        hud.bar(nil)
    end
end

-- Landed: what stays on the screen for 15 s.
function mode.land()
    hud.title(if last then "TIME " .. clock(last) else "NO RUN FINISHED")
    hud.sub(if best.value then "BEST " .. clock(best.value) else taken .. " OF " .. RINGS .. " RINGS")
end

return mode
