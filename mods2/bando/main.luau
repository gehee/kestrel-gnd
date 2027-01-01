-- Bando: a building of light to fly into, the way an abandoned one is flown. One gap is lit:
-- through it scores, the more the sooner after the one before, and another is lit. Any other
-- gap scores a little, the dive from the roof down the shaft the most. Through a wall or a
-- floor scores nothing and ends the chain.
local building = require("building")
local wave = require("wave")
local look = require("look")
local mode = {}

local GAP, LIT, DIVE = 25, 100, 250   -- points
local CHAIN = 15        -- seconds: the next lit gap within this is worth once more its points,
local MOST = 5          -- up to so many times
local SAME = 3          -- the same gap again sooner than this: nothing

local score, chain, passed, lit, walls, dives = 0, 0, 0, 0, 0, 0
local lit_at, hit_at, last_at = 0, 0, 0
local last = 0          -- the gap flown through last
local told = {}

function mode.start()
    score, chain, passed, lit, walls, dives = 0, 0, 0, 0, 0, 0
    lit_at, hit_at, last_at, last = -math.huge, -math.huge, -math.huge, 0
    building.none()
    look.start()
    mode.show()
end

function mode.update(dt)
    building.step(dt, told, look.ready())
    look.step()
end

function told.pass(gap)
    if not gap.lit and not gap.dive and gap.id == last and time.now - last_at < SAME then
        last_at = time.now
        return          -- back and forth through the same one
    end
    last, last_at = gap.id, time.now
    passed += 1
    if gap.lit or gap.dive then hud.streaks(1) end
    local points = GAP
    if gap.lit then
        chain = time.now - lit_at <= CHAIN and math.min(chain + 1, MOST) or 1
        lit_at = time.now
        lit += 1
        points = LIT * chain
        building.light()
    end
    if gap.dive then
        dives += 1
        points += DIVE
    end
    local before = best.value or 0
    local new = before > 0 and score <= before and score + points > before
    score += points
    local more = gap.lit and chain > 1
    sound.play(new and "best" or (gap.dive or more) and "bonus" or gap.lit and "point" or "pass")
    if gap.dive then
        hud.flash("SHAFT DIVE +" .. points)
    elseif more then
        hud.flash(string.format("LIT GAP +%d  x%d", points, chain))
    else
        hud.flash((gap.lit and "LIT GAP +" or "GAP +") .. points)
    end
end

local THROUGH = { wall = "THROUGH A WALL", floor = "THROUGH A FLOOR", roof = "THROUGH THE ROOF" }

function told.hit(what, which)
    look.hit(which)
    if time.now - hit_at > 1 then
        walls += 1
        sound.play("crash")
        hud.flash(THROUGH[what], "bad")
    end
    hit_at = time.now
    chain = 0
end

function mode.show()
    local state = building.state
    hud.bar(nil)
    if building.pull_out() then
        hud.title("PULL OUT")
        hud.sub("ITS LOWEST FLOOR IS UNDER YOU", "warn")
        return
    end
    hud.title(state == "up" and "BANDO " .. score or "BANDO")
    if state == "indoors" then
        hud.sub("NOT INDOORS", "warn")
    elseif state == "low" then
        hud.sub("NO ROOM UNDER THE CEILING SET", "warn")
    elseif field.far then
        hud.sub(field.bounded and "OUT OF THE PLAY AREA: FLY BACK" or "TOO FAR OUT: FLY BACK", "warn")
    elseif state ~= "up" then
        if building.no_room then
            hud.sub("THE PLAY AREA IS TOO SMALL FOR THIS", "warn")
        else
            hud.sub("LOOKING FOR ROOM")
        end
    elseif not building.lit then
        hud.sub("TOO NEAR THE GROUND HERE", "warn")
    elseif wave.state() == "waiting" then
        hud.sub(wave.near() and "TURN TO THE MARKER: IT COMES UP THERE" or "FLY TO THE MARKER: IT COMES UP THERE")
    else
        local where = building.where(building.lit)
        local left = CHAIN - (time.now - lit_at)
        if chain > 0 and left > 0 then
            hud.sub(string.format("LIT GAP %s   x%d NOW", where, math.min(chain + 1, MOST)))
            hud.bar(left / CHAIN)
        else
            hud.sub("LIT GAP " .. where)
        end
    end
end

local function count(n, one, more) return n .. " " .. (n == 1 and one or more) end

function mode.land()
    if score > 0 then best.submit(score) end
    hud.title("BANDO " .. score)
    hud.sub(string.format("%s  %d LIT  %s  %s   BEST %d", count(passed, "GAP", "GAPS"), lit, count(dives, "DIVE", "DIVES"),
        count(walls, "WALL", "WALLS"), math.max(best.value or 0, score)))
end

return mode
