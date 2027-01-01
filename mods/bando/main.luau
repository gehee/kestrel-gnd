-- Bando: a building of light to fly into, the way an abandoned one is flown. One gap is lit:
-- through it scores, the more the sooner after the one before, and another is lit. Any other
-- gap scores a little, the dive from the roof down the shaft the most. Through a wall or a
-- floor scores nothing and ends the chain.
local mode = {}

local GAP, LIT, DIVE = 25, 100, 250   -- points
local CHAIN = 15        -- seconds: the next lit gap within this is worth once more its points,
local MOST = 5          -- up to so many times
local SAME = 3          -- the same gap again sooner than this: nothing

local building = nil
local score, chain, passed, lit, walls, dives = 0, 0, 0, 0, 0, 0
local lit_at, hit_at, last_at = 0, 0, 0
local last = 0          -- the gap flown through last

function mode.start()
    score, chain, passed, lit, walls, dives = 0, 0, 0, 0, 0, 0
    lit_at, hit_at, last_at, last = -math.huge, -math.huge, -math.huge, 0
    building = world.add("building")
    mode.show()
end

-- It stands: the first gap to be lit is on the side of the take-off.
function mode.placed(thing) building:light(true) end

function mode.pass(thing, gap)
    if not gap.lit and not gap.dive and gap.id == last and time.now - last_at < SAME then
        last_at = time.now
        return          -- back and forth through the same one
    end
    last, last_at = gap.id, time.now
    passed += 1
    local points = GAP
    if gap.lit then
        chain = time.now - lit_at <= CHAIN and math.min(chain + 1, MOST) or 1
        lit_at = time.now
        lit += 1
        points = LIT * chain
        building:light()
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

function mode.hit(thing, what)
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
    if building.pull_out then
        hud.title("PULL OUT")
        hud.sub("ITS LOWEST FLOOR IS UNDER YOU", "warn")
        return
    end
    hud.title(state == "up" and "BANDO " .. score or "BANDO")
    if state == "indoors" then
        hud.sub("NOT INDOORS", "warn")
    elseif state == "low" then
        hud.sub("NO ROOM UNDER THE CEILING SET", "warn")
    elseif state ~= "up" then
        hud.sub("LOOKING FOR ROOM")
    elseif building.lit then
        local left = CHAIN - (time.now - lit_at)
        if chain > 0 and left > 0 then
            hud.sub(string.format("LIT GAP %s   x%d NOW", building.lit, math.min(chain + 1, MOST)))
            if not field.far then hud.bar(left / CHAIN) end
        else
            hud.sub("LIT GAP " .. building.lit)
        end
    elseif not field.far then      -- (too far out: the goggles say so)
        hud.sub("TOO NEAR THE GROUND HERE", "warn")
    end
end

local function count(n, one, more) return n .. " " .. (n == 1 and one or more) end

function mode.land()
    if score > 0 then best.submit(score) end
    hud.title("BANDO " .. score)
    hud.sub(string.format("%s  %d LIT  %s  %s   BEST %d", count(passed, "GAP", "GAPS"), lit, count(dives, "DIVE", "DIVES"),
        count(walls, "WALL", "WALLS"), best.value or 0))
end

return mode
