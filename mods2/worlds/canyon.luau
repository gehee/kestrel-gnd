-- The canyon: in at the falling water, down the river and out over the edge is a run against the
-- clock. Arches, covered stretches and tunnels to be found, narrows flown without touching the
-- sides, and rock passed close by score points - and flying about with no aim is as good.
-- Each canyon has a number; the option Canyon keeps one, else each flight has another.
local river = require("river")
local me = {}

local POINTS = { arch = 100, cave = 150, tunnel = 250 }
local AGAIN = 25                -- one of those that was found already
local NARROW, MOST = 50, 5      -- narrows flown clean: one after the other up to so many times that
local RUN, CLEAN = 200, 300     -- a run, and a run without touching rock
local ROCK = 3                  -- seconds on the clock for touching it

local canyon = nil
local score, chain, hits, runs = 0, 0, 0, 0
local late, clean = 0, false    -- of the run: seconds for rock, and none touched
local rock_at, hit_at, close_at = 0, 0, 0
local another = false           -- the pilot asked for another one: not the one kept, until the next flight
local best_run, of = nil, 0     -- the best run, and the number of the canyon it was flown in

local WORDS = { run = "RIVER RUN: IN HERE", arch = "ARCH " .. POINTS.arch, cave = "COVERED WAY " .. POINTS.cave, tunnel = "TUNNEL " .. POINTS.tunnel }

-- same: the canyon there is stays
local function add(same) canyon = river.new(if another then 0 else settings.canyon, me, WORDS, same) end

-- What the panel's card says: the best run in this canyon, or else the most points in any.
local function card()
    best.words(best_run and string.format("NO. %d IN %.1f S", of, best_run) or "")
end

function me.ready()
    hud.ready("SKY CANYON", "TAKE OFF AND FLY A LITTLE: IT COMES UP ALL AROUND")
    best.show("canyon")
    card()
end

function me.start()
    score, chain, hits, runs = 0, 0, 0, 0
    late, clean = 0, false
    rock_at, hit_at, close_at = -math.huge, -math.huge, -math.huge
    best.show("canyon")
    add()
    me.show()
end

function me.again()
    another = true
    canyon.remove()
    add()
    me.show()
end

function me.update() canyon.step() end
-- Before a flight: laid out by the time it takes off.
function me.ground() river.prepare(settings.canyon) end

function me.field_changed()
    best_run = nil
    -- (The field got its number: what stands stays. Another area, a lower ceiling: it is laid out anew, in the air too.)
    if canyon and not canyon.gone and (another or drone.flying and canyon.misfit()) then      -- (the one kept is back)
        another = false
        canyon.remove()
        add()
    end
    card()
end

function me.placed()
    hud.flash("CANYON " .. canyon.number)
    hud.offer("canyon", canyon.number)
end

local function add_points(points, what)
    score += points
    sound.play("point")
    hud.flash(what .. " +" .. points)
end

function me.close(m)
    if time.now - close_at <= 1.5 then return end
    close_at = time.now
    if m <= 2 then add_points(20, "VERY CLOSE") else add_points(10, "CLOSE") end
end

local NAME = { arch = "ARCH", cave = "CAVE", tunnel = "TUNNEL" }

function me.pass(what)
    if what.where == "narrows" then
        if hit_at > what.since then return end          -- touched on the way
        chain = math.min(chain + 1, MOST)
        local points = NARROW * chain
        score += points
        sound.play(chain > 1 and "bonus" or "point")
        hud.flash("CLEAN NARROWS +" .. points .. (chain > 1 and "  X" .. chain or ""))
    elseif what.first then
        score += POINTS[what.where]
        sound.play("bonus")
        hud.flash(string.format("%s +%d  %d OF %d", NAME[what.where], POINTS[what.where], canyon.found, canyon.finds))
    else
        add_points(AGAIN, NAME[what.where])
    end
end

function me.hit()
    if time.now - rock_at > 1.5 then
        hits += 1
        hit_at = time.now
        chain = 0
        clean = false
        sound.play("crash")
        if canyon.running then
            late += ROCK
            hud.flash("INTO THE ROCK  +" .. ROCK .. " S", "bad")
        else
            hud.flash("INTO THE ROCK", "bad")
        end
    end
    rock_at = time.now
end

function me.run_start()
    late, clean = 0, true
    sound.play("go")
    hud.flash("GO")
end

function me.run_end(seconds)
    runs += 1
    local took = seconds + late
    local new = not best_run or took < best_run
    if new then
        best_run, of = took, canyon.number
        card()
    end
    sound.play(new and runs > 1 and "best" or "done")
    score += RUN + (clean and CLEAN or 0)
    hud.flash(string.format("%s%.1f S%s", new and runs > 1 and "BEST " or "", took, clean and "  CLEAN" or ""))
end

function me.run_lost()
    sound.play("over")
    hud.flash("RUN OVER", "bad")
end

function me.show()
    if best_run and canyon.number ~= of then            -- it was another canyon's
        best_run = nil
        card()
    end
    local state = canyon.state
    local found = string.format("FOUND %d OF %d   THROUGH THE FALLING WATER: A RUN", canyon.found, canyon.finds)
    hud.bar(nil)
    if state == "up" and canyon.running and not field.far then
        hud.title(string.format("%.1f S", canyon.run_time + late))
    else
        hud.title(state == "up" and "SKY CANYON " .. score or "SKY CANYON")
    end
    if state == "indoors" then
        hud.sub("NOT INDOORS", "warn")
    elseif state == "low" then
        hud.sub("NO ROOM UNDER THE CEILING SET", "warn")
    elseif field.far or canyon.no_room then             -- (the goggles say it only while nothing is up to fly to)
        hud.sub(field.far and (field.bounded and "OUT OF THE PLAY AREA: FLY BACK" or "TOO FAR OUT: FLY BACK") or "THE PLAY AREA IS TOO SMALL FOR THIS", "warn")
    elseif state == "crowded" then
        hud.sub("FLY BACK TO THE TAKE-OFF: IT COMES UP WHERE YOU ARE", "warn")
    elseif state ~= "up" then
        local part = canyon.part()
        hud.sub(string.format("LAYING IT OUT   %d%%", math.floor(100 * part)))
        hud.bar(part)
    elseif canyon.words() then
        hud.sub(canyon.words())
    elseif canyon.running then
        if canyon.away > 1 then
            hud.sub("BACK TO THE RIVER", "warn")
        else
            hud.sub("DOWN THE RIVER, OVER THE EDGE" .. (best_run and string.format("   BEST %.1f", best_run) or ""))
        end
        hud.bar(canyon.done)
    else
        hud.sub(found .. (best_run and string.format(", BEST %.1f S", best_run) or ""))
    end
end

function me.land()
    another = false
    if score > 0 then best.submit(score, "canyon") end
    hud.title("SKY CANYON " .. score)
    hud.sub(string.format("NO. %d  %sFOUND %d OF %d  %d %s", canyon.number, best_run and string.format("BEST RUN %.1f S  ", best_run) or "",
        canyon.found, canyon.finds, hits, hits == 1 and "HIT" or "HITS"))
end

return me
