-- Ring Rush: as many rings as you can in 30 seconds. The first ring starts the clock.
local ring_model = assets.model("assets/ring.glb")     -- read at the top, before the flight

local mode = {}

local SECONDS = 30
local RADIUS = { 4, 3, 2 }   -- metres, for settings.ring_size 0, 1, 2 (a choice counts from 0, a list from 1)

local ring = nil             -- the ring that is up
local count = 0              -- rings flown through in this run
local ends = nil             -- time.now when the run is over; nil: the clock is not running
local last = nil             -- the last run's result

local function next_ring()
    ring = scene.add(ring_model, {
        place = { ahead = { 30, 60 } },
        size = RADIUS[settings.ring_size + 1] * ring_model.width,   -- its opening is 1 m in the file
        tint = hud.colors.next,
        target = true,
    })
end

-- Take-off, or the pilot starts over. Everything added before is gone.
function mode.start()
    count, ends, last = 0, nil, nil
    next_ring()
end

-- Each picture: is the time up?
function mode.update(dt)
    if ends and time.now >= ends then
        last, ends, count = count, nil, 0
        if best.submit(last) then            -- true: better than ever with this ring size
            hud.flash("NEW BEST " .. last, "good")
            sound.play("best")               -- the goggles' own sound
        else
            hud.flash("TIME IS UP", "good")
            sound.play("done")
        end
    end
end

-- It flew through the ring.
function mode.pass(thing)
    thing:remove()
    if not ends then ends = time.now + SECONDS end
    count += 1
    sound.play("ring")                       -- ours, from sounds.json
    next_ring()
end

-- Each picture, last: what the pilot reads.
function mode.show()
    if ends then
        hud.title(string.format("%d   %.0f S", count, ends - time.now))
        hud.bar((ends - time.now) / SECONDS)
    else
        hud.title(if last then "RINGS " .. last else "RING RUSH")
        hud.bar(nil)
    end
    hud.sub(if ring.up then string.format("RING %.0f M", ring.dist) else "NEXT RING COMING")
end

-- Landed: the result, on the screen for 15 s.
function mode.land()
    hud.title(if last then "RINGS " .. last else "NO RUN FINISHED")
    hud.sub(if best.value then "BEST " .. best.value else "THE CLOCK RUNS FOR 30 SECONDS")
end

return mode
