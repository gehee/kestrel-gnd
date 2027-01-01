-- Coin Run: twenty coins about the field, taken in any order against the clock. The first one
-- taken starts it, the last one stops it.
--
-- The coins hang where the quad has flown: the first time at a place, flying round it sets them.
-- In a play area they are spread over it at once. Then they are kept, with the best time, for the
-- next time there. Down starts the run again; Down twice sets new coins.
local mode = {}

local COINS = 20
local READY = 3         -- all out: the clock can start this much later
local AGAIN = 8         -- seconds after a run: the next starts by itself
local NEW = 4           -- Down twice within this: new coins
local LOOK = 2          -- no room in the play area: looked for again after so long
local SOON = 6          -- seconds between two coins that count as one row
local LADDER = { 0, 2, 4, 7, 9, 12 }   -- and what they sound like: semitones
local EDGE = 0.7        -- a coin nearer than this to the edge of another play area is not in it

-- The coins are kept: whenever the thing is made, it has the ones there were.
local LIKE = { count = COINS, take = 3, apart = 10, closer = 6, closer_after = 90, clear_of_home = 10, bright = 5, keep = true }
local coins = world.add("coins", LIKE)   -- (here too: coins kept from another day are seen before the first take-off)
world.streaks(1.5)

local state = "ready"           -- with all the coins out: "ready" (the first taken starts the clock), "run", "done"
local t0, last = 0, 0           -- when the clock started; what the last run took
local ready_at, done_at = 0, 0
local down_at = -math.huge      -- Down, once
local look_at = -math.huge
local row, took_at = 1, -math.huge   -- coins taken one soon after another, and when the last was
local took_off = false          -- start() ran, and nothing since has said what starts over

-- A time as it is read: 48.20, 1:07.45.
local function clock(s)
    s = math.max(0, s)
    local m = math.floor(s / 60)
    if m > 0 then return string.format("%d:%05.2f", m, s - m * 60) end
    return string.format("%.2f", s)
end

-- What is read. On the ground the same is read as in the air: before the first flight too.
local function say()
    local title, sub, how
    if not coins.full and field.bounded then
        title = "COIN RUN"
        if coins.no_room then
            sub, how = "THE PLAY AREA IS TOO SMALL FOR THIS", "warn"
        else
            sub = string.format("TAKE OFF: %d COINS IN THE PLAY AREA", COINS)
        end
    elseif not coins.full then
        title = string.format("COINS OUT %d OF %d", coins.out, COINS)
        sub = "FLY ROUND THE FIELD: THEY ARE LEFT WHERE YOU FLY"
    else
        local top = if coins.best > 0 then "   BEST " .. clock(coins.best) else ""
        if state == "done" then
            title = "TIME " .. clock(last)
            sub = string.format("ALL %d COINS%s", COINS, top)
        elseif state == "run" then
            title = clock(time.now - t0)
            sub = string.format("%d OF %d COINS%s", COINS - coins.left, COINS, top)
        else
            title = COINS .. " COINS"
            sub = "THE FIRST STARTS THE CLOCK" .. top
        end
    end
    hud.title(title)
    hud.sub(sub, how or "important")   -- (the coins are where they are: no line of the goggles' own over it)
    hud.ready(title, sub, how)
end

-- The best time is the coins', and kept with them: the card shows that one.
local function card()
    best.clear()
    if coins.best > 0 then best.submit(coins.best) end
end

-- The run from its start: every coin is there again, and the first taken starts the clock.
local function from_the_start()
    took_off = false
    coins:back()
    state, ready_at = "ready", time.now or 0
end

-- New coins: the ones there are go, and their best time with them.
local function new_coins()
    coins:clear()
    card()
    last, down_at, look_at = 0, -math.huge, -math.huge
    from_the_start()
end

-- The last one is out.
local function all_out()
    from_the_start()
    ready_at = time.now + READY
    hud.flash(COINS .. " COINS OUT: GO", "good")
    sound.play("go")
end

-- The goggles call this at a take-off, and before restart, again and field_changed. The thing is
-- made anew here; what starts over is said in each of those three, and for a take-off in update.
function mode.start()
    coins = world.add("coins", LIKE)
    took_off = true
end

function mode.update(dt)
    if took_off then from_the_start() end   -- a take-off: the run from its start
    if not coins.full then
        if field.bounded then
            -- In a play area: all of them over it, at once. No room for them: looked for again now and then.
            if time.now >= look_at then
                if coins:spread() then all_out() else look_at = time.now + LOOK end
            end
        elseif coins:leave() and coins.full then
            -- Without one: left where the quad flies, one by one, each clear of the others.
            all_out()
        end
    elseif state == "done" and time.now - done_at > AGAIN then
        from_the_start()
    end
    coins.live = coins.full and state ~= "done" and time.now >= ready_at
end

-- One was taken. The first starts the clock, the last stops it.
function mode.take(thing)
    if state == "ready" then state, t0 = "run", time.now end
    if coins.left > 0 then
        -- One soon after another rings higher, up to an octave.
        row = if time.now - took_at < SOON then math.min(row + 1, #LADDER) else 1
        took_at = time.now
        sound.play("point", { pitch = LADDER[row] })
        return
    end
    state, done_at = "done", time.now
    last = time.now - t0
    sound.play(if coins.best > 0 and last < coins.best then "best" else "done")
    if coins.best <= 0 or last < coins.best then
        coins.best = last
        card()
        hud.flash("BEST TIME " .. clock(last), "good")
    else
        hud.flash("TIME " .. clock(last), "bad")
    end
end

function mode.show()
    say()
end

-- Landed in the middle of a run: it does not count. The coins stay.
function mode.land()
    if state == "run" then from_the_start() end
    say()
end

-- Down: the run from its start. Once more within 4 s: new coins.
local function down()
    if coins.full and time.now >= down_at and time.now - down_at < NEW then
        new_coins()
        hud.flash("NEW COINS", "good")
        return
    end
    if coins.full then
        hud.flash("ONCE MORE: NEW COINS", "bad")
        down_at = time.now
    end
    from_the_start()
end

function mode.restart()
    down()
    say()
end

-- The pilot's button. In a play area new coins are out at once. Without one it takes a flight
-- round the field to set them, so it is asked for twice, as with Down.
function mode.again()
    hud.flash("", "bad")   -- (the goggles' own PLACED AGAIN is not so here)
    if field.bounded then
        new_coins()
        hud.flash("NEW COINS", "good")
    else
        down()
    end
    say()
end

-- The play area is another, or there is none any more. The coins there are stay if they are all
-- out and all in it, and a run that is on goes on; else there are new ones.
function mode.field_changed()
    local stay
    if field.bounded then
        stay = coins.full and coins:inside(EDGE)
    else
        stay = coins.full or coins.out == 0
    end
    took_off = false
    if not stay then new_coins() end
    card()   -- (coins kept from another day come in here, with their best time)
    say()
end

say()
return mode
