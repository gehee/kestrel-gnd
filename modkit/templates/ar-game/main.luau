-- My Mod: a gate comes up ahead; through it is a point, and the next one comes up.
-- Start here: AGENTS.md has everything a mod can use.
-- Models are read here, at the top, while the pilot is still on the ground.
local gate_model = assets.model("assets/gate.glb")     -- made by src/make_gate.py, or by you in Blender

local mode = {}

local score = 0
local gate = nil

local function next_gate()
    gate = scene.add(gate_model, {
        place = { ahead = { 40, 80 } },                -- the goggles find a free place 40 to 80 m ahead
        size = if field.indoor then 1 else 7,          -- its longest side, metres
        tint = hud.colors.next,                        -- the colour of the pilot's theme
        target = true,                                 -- an arrow points to it
    })
end

-- The quad took off (or the run starts over): everything added before is gone.
function mode.start()
    score = 0
    next_gate()
end

-- It flew through the gate (the object named gate_1 in the model).
function mode.pass(thing, how)
    thing:remove()
    score += 1
    best.submit(score)
    hud.flash("+1", "good")
    hud.streaks(1)
    sound.play("pass")
    next_gate()
end

-- Each picture: what the pilot reads.
function mode.show()
    hud.title("SCORE " .. score)
    hud.sub(if gate.up then string.format("GATE %.0f M", gate.dist) else "NEXT GATE COMING")
end

-- Landed: the result, on the screen for 15 s.
function mode.land()
    hud.title("SCORE " .. score)
    hud.sub("BEST " .. (best.value or 0))
end

return mode
