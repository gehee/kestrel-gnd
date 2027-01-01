-- The shapes that both worlds use, made once while the script is read, and words over a thing.
local skin = require("skin")
local V = vector.create

local shapes = {}
shapes.rock = skin.pool(56, { unlit = true, one_side = true })
shapes.wet = skin.pool(6, { unlit = true, one_side = true, image = "assets/water.png" })
-- (to mark a place with: not to be seen)
shapes.nothing = assets.mesh({ V(-0.1, 0, 0), V(0.1, 0, 0), V(0, 0, 0.1) }, { 1, 2, 3 }, { unlit = true })

function shapes.words(thing, text, colour)
    if text then                                  -- (not over the score)
        local sees, x, y = view.sees(thing.pos)
        if not sees or (y < 0.2 and math.abs(x - 0.5) < 0.22) then text = nil end
    end
    if thing.label ~= text then
        thing.label = text
        if text then thing.label_tint = colour end
    end
end

return shapes
