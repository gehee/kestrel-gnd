-- Worlds: a world in the air to fly in. Its option World says which: a floating island with
-- tunnels (island.luau), a canyon with a river (canyon.luau), or one of the two each flight.
local mode = {}
local ISLAND, CANYON, SURPRISE = 0, 1, 2     -- settings.world

local worlds = { [ISLAND] = require("island"), [CANYON] = require("canyon") }
local now = nil                              -- the one of this flight

local function chosen()
    local which = settings.world
    if which == SURPRISE then which = rng.int(ISLAND, CANYON) end
    return worlds[which]
end

local function ready()
    if settings.world == SURPRISE then
        hud.ready("WORLDS", "TAKE OFF: AN ISLAND OR A CANYON COMES UP")
        best.words("")
    else
        worlds[settings.world].ready()
    end
end
ready()

-- (Down and the pilot's button stay in the same world)
function mode.start()
    now = now or chosen()
    now.start()
end

function mode.again() if now.again then now.again() end end
-- (also on the ground: a best run was one in the canyon there was)
function mode.field_changed() worlds[CANYON].field_changed() end
function mode.settings_changed() ready() end

function mode.placed(thing) now.placed(thing) end
function mode.pass(thing, what) now.pass(thing, what) end
function mode.hit(thing) now.hit(thing) end
function mode.show() now.show() end

-- The canyon's own.
function mode.close(thing, m) now.close(thing, m) end
function mode.run_start(thing) now.run_start(thing) end
function mode.run_end(thing, seconds) now.run_end(thing, seconds) end
function mode.run_lost(thing) now.run_lost(thing) end

function mode.land()
    now.land()
    now = nil
end

return mode
