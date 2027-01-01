-- The floating island: tunnels through its rock, one entrance of them lit. In there and out at
-- the other end scores, by the tunnel, and more the sooner after the one before; any other way
-- through scores a little. Into the rock scores nothing and ends the chain.
local isle = require("isle")
local me = {}

local POINTS = { straight = 100, sloping = 150, curved = 200, shaft = 250 }
local OTHER = 25        -- a tunnel, or a way through it, that is not the lit one
local CHAIN = 30        -- seconds: out of the next lit tunnel within this is worth once more its points,
local MOST = 5          -- up to so many times

local PASSED = { straight = "TUNNEL", sloping = "SLOPE", curved = "CURVE", shaft = "SHAFT" }
local OVER = { straight = "STRAIGHT", sloping = "SLOPING", curved = "CURVED", shaft = "SHAFT" }
local LIT = { straight = "STRAIGHT TUNNEL", sloping = "SLOPING TUNNEL", curved = "CURVED TUNNEL", shaft = "SHAFT, FROM THE TOP" }

local island = nil
local score, chain, passed, lit, hits = 0, 0, 0, 0, 0
local lit_at, hit_at = 0, 0

function me.ready()
    hud.ready("FLOATING ISLAND", "TAKE OFF: AN ISLAND WITH TUNNELS COMES UP AHEAD")
    best.show("island")
    best.words("")
end

function me.start()
    score, chain, passed, lit, hits = 0, 0, 0, 0, 0
    lit_at, hit_at = -math.huge, -math.huge
    best.show("island")
    best.words("")
    island = isle.new(me)
    me.show()
end

function me.update() island.step() end
function me.placed() island.light() end

function me.pass(tunnel)
    passed += 1
    local points = OTHER
    if tunnel.lit then
        chain = tunnel.at - lit_at <= CHAIN and math.min(chain + 1, MOST) or 1
        lit_at = tunnel.at
        lit += 1
        points = POINTS[tunnel.where] * chain
        island.light()
    end
    local before = best.value or 0
    local new = before > 0 and score <= before and score + points > before
    score += points
    local more = tunnel.lit and chain > 1
    sound.play(new and "best" or more and "bonus" or tunnel.lit and "point" or "pass")
    if more then
        hud.flash(string.format("%s +%d  x%d", PASSED[tunnel.where], points, chain))
    else
        hud.flash((tunnel.lit and PASSED[tunnel.where] or "TUNNEL") .. " +" .. points)
    end
end

function me.hit()
    if time.now - hit_at > 1 then
        hits += 1
        sound.play("crash")
        hud.flash("INTO THE ROCK", "bad")
    end
    hit_at = time.now
    chain = 0
end

function me.show()
    local state, way = island.state, island.lit
    local left = CHAIN - (time.now - lit_at)
    local times = chain > 0 and left > 0 and math.min(chain + 1, MOST) or 1
    if way then island.label(OVER[way] .. " " .. POINTS[way] * times) end
    hud.bar(nil)
    if island.pull_out then
        hud.title("PULL OUT")
        hud.sub("THE SHAFT BENDS OUT TO THE SIDE", "warn")
        return
    end
    hud.title(state == "up" and "FLOATING ISLAND " .. score or "FLOATING ISLAND")
    if state == "indoors" then
        hud.sub("NOT INDOORS", "warn")
    elseif state == "low" then
        hud.sub("NO ROOM UNDER THE CEILING SET", "warn")
    elseif field.far or island.no_room then             -- (the goggles say it only while nothing is up to fly to)
        hud.sub(field.far and (field.bounded and "OUT OF THE PLAY AREA: FLY BACK" or "TOO FAR OUT: FLY BACK") or "THE PLAY AREA IS TOO SMALL FOR THIS", "warn")
    elseif state == "crowded" then
        hud.sub("FLY CLEAR: IT COMES UP WHERE YOU ARE")
    elseif state ~= "up" then
        local part = island.part()
        if part then
            hud.sub(string.format("MAKING THE ISLAND   %d%%", math.floor(100 * part)))
            hud.bar(part)
        else
            hud.sub("LOOKING FOR ROOM")
        end
    elseif island.words() then
        hud.sub(island.words())
    elseif island.flying then
        hud.sub(island.flying == "lit" and "ON THROUGH TO THE EXIT" or "NOT THE LIT WAY: ON THROUGH")
    elseif way and times > 1 then
        hud.sub(string.format("LIT: %s   x%d NOW", LIT[way], times))
        if not field.far then hud.bar(left / CHAIN) end
    elseif way then
        hud.sub("LIT: " .. LIT[way])
    end
end

local function count(n, one) return n .. " " .. one .. (n == 1 and "" or "S") end

function me.land()
    if score > 0 then best.submit(score, "island") end
    hud.title("FLOATING ISLAND " .. score)
    hud.sub(string.format("%s  %d LIT  %s   BEST %d", count(passed, "TUNNEL"), lit, count(hits, "HIT"), best.value or 0))
end

return me
